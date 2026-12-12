#include "bbifreader.h"

#include <cstring>

namespace berryreader {
namespace core {

BbifMemorySource::BbifMemorySource(const std::vector<unsigned char> &bytes)
    : m_bytes(bytes)
{
}

unsigned long long BbifMemorySource::size() const
{
    return static_cast<unsigned long long>(m_bytes.size());
}

bool BbifMemorySource::readAt(unsigned long long offset, std::size_t length, unsigned char *out)
{
    const unsigned long long total = size();
    if (offset > total || static_cast<unsigned long long>(length) > total - offset) {
        return false;
    }
    if (length > 0 && out != 0) {
        std::memcpy(out, &m_bytes[static_cast<std::size_t>(offset)], length);
    }
    return true;
}

BbifReader::BbifReader()
    : m_open(false)
    , m_content(0)
    , m_index(0)
{
}

bool BbifReader::open(BbifByteSource *contentSource, BbifByteSource *indexSource,
                      const unsigned char *stylesData, std::size_t stylesSize)
{
    m_open = false;
    m_content = 0;
    m_index = 0;
    m_styles.clear();

    if (contentSource == 0 || indexSource == 0) {
        return false;
    }
    unsigned char chdrBuf[kBbifHeaderBytes];
    if (!contentSource->readAt(0, kBbifHeaderBytes, chdrBuf) ||
        !decodeContentHeader(chdrBuf, &m_contentHeader)) {
        return false;
    }
    unsigned char ihdrBuf[kBbifIndexHeaderBytes];
    if (!indexSource->readAt(0, kBbifIndexHeaderBytes, ihdrBuf) ||
        !decodeIndexHeader(ihdrBuf, &m_indexHeader)) {
        return false;
    }
    if (m_contentHeader.totalBlocks != m_indexHeader.recordCount) {
        return false;
    }
    const unsigned long long expectedIdxSize =
        static_cast<unsigned long long>(kBbifIndexHeaderBytes) +
        static_cast<unsigned long long>(m_indexHeader.recordCount) *
            static_cast<unsigned long long>(kBbifIndexRecordBytes);
    if (indexSource->size() != expectedIdxSize) {
        return false;
    }
    if (!decodeStylesTable(stylesData, stylesSize, &m_styles)) {
        return false;
    }
    m_content = contentSource;
    m_index = indexSource;
    m_open = true;
    return true;
}

bool BbifReader::readIndexRecord(unsigned long blockId, BbifIndexRecord *out) const
{
    if (!m_open || blockId >= m_indexHeader.recordCount || out == 0) {
        return false;
    }
    const unsigned long long off =
        static_cast<unsigned long long>(kBbifIndexHeaderBytes) +
        static_cast<unsigned long long>(blockId) *
            static_cast<unsigned long long>(kBbifIndexRecordBytes);
    unsigned char buf[kBbifIndexRecordBytes];
    if (!m_index->readAt(off, kBbifIndexRecordBytes, buf) || !decodeIndexRecord(buf, out)) {
        return false;
    }
    return out->blockId == blockId;
}

bool BbifReader::readIndexPage(unsigned long firstBlockId, std::size_t maxCount,
                               std::vector<BbifIndexRecord> *out) const
{
    if (!m_open || out == 0) {
        return false;
    }
    out->clear();
    if (firstBlockId >= m_indexHeader.recordCount || maxCount == 0) {
        return true;
    }
    const unsigned long avail = m_indexHeader.recordCount - firstBlockId;
    const std::size_t count = static_cast<std::size_t>(
        avail < static_cast<unsigned long>(maxCount) ? avail : static_cast<unsigned long>(maxCount));
    std::vector<unsigned char> raw(count * kBbifIndexRecordBytes);
    const unsigned long long off =
        static_cast<unsigned long long>(kBbifIndexHeaderBytes) +
        static_cast<unsigned long long>(firstBlockId) *
            static_cast<unsigned long long>(kBbifIndexRecordBytes);
    if (!m_index->readAt(off, raw.size(), &raw[0])) {
        return false;
    }
    out->resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        if (!decodeIndexRecord(&raw[i * kBbifIndexRecordBytes], &(*out)[i]) ||
            (*out)[i].blockId != firstBlockId + static_cast<unsigned long>(i)) {
            out->clear();
            return false;
        }
    }
    return true;
}

bool BbifReader::findChapterRange(unsigned long chapterIndex, unsigned long *firstBlockId,
                                  unsigned long *blockCount) const
{
    if (!m_open || chapterIndex >= m_indexHeader.chapterCount || m_indexHeader.recordCount == 0) {
        return false;
    }
    // Lower bound: first record with rec.chapterIndex >= chapterIndex.
    unsigned long lo = 0;
    unsigned long hi = m_indexHeader.recordCount;
    while (lo < hi) {
        const unsigned long mid = lo + (hi - lo) / 2;
        BbifIndexRecord rec;
        if (!readIndexRecord(mid, &rec)) {
            return false;
        }
        if (rec.chapterIndex < chapterIndex) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo >= m_indexHeader.recordCount) {
        return false;
    }
    BbifIndexRecord firstRec;
    if (!readIndexRecord(lo, &firstRec) || firstRec.chapterIndex != chapterIndex) {
        return false;
    }
    // Upper bound: first record with rec.chapterIndex > chapterIndex.
    unsigned long uLo = lo;
    unsigned long uHi = m_indexHeader.recordCount;
    while (uLo < uHi) {
        const unsigned long mid = uLo + (uHi - uLo) / 2;
        BbifIndexRecord rec;
        if (!readIndexRecord(mid, &rec)) {
            return false;
        }
        if (rec.chapterIndex <= chapterIndex) {
            uLo = mid + 1;
        } else {
            uHi = mid;
        }
    }
    if (firstBlockId != 0) {
        *firstBlockId = lo;
    }
    if (blockCount != 0) {
        *blockCount = uLo - lo;
    }
    return true;
}

bool BbifReader::findBlockAtCodepoint(unsigned long chapterIndex, unsigned long codepointOffset,
                                      BbifIndexRecord *out) const
{
    if (!m_open || out == 0) {
        return false;
    }
    unsigned long first = 0;
    unsigned long count = 0;
    if (!findChapterRange(chapterIndex, &first, &count) || count == 0) {
        return false;
    }
    // Binary search last block whose cumCodepoints <= codepointOffset.
    unsigned long lo = 0;
    unsigned long hi = count;
    while (lo + 1 < hi) {
        const unsigned long mid = lo + (hi - lo) / 2;
        BbifIndexRecord rec;
        if (!readIndexRecord(first + mid, &rec)) {
            return false;
        }
        if (rec.cumCodepoints <= codepointOffset) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return readIndexRecord(first + lo, out);
}

bool BbifReader::locateChapterOffset(unsigned long chapterIndex, unsigned long chapterOffset,
                                     BbifIndexRecord *out, unsigned long *offsetInBlock) const
{
    BbifIndexRecord rec;
    if (!findBlockAtCodepoint(chapterIndex, chapterOffset, &rec)) {
        return false;
    }
    unsigned long inBlock = chapterOffset >= rec.cumCodepoints ? chapterOffset - rec.cumCodepoints : 0UL;
    if (inBlock > rec.codepointCount) {
        inBlock = rec.codepointCount;
    }
    if (out != 0) {
        *out = rec;
    }
    if (offsetInBlock != 0) {
        *offsetInBlock = inBlock;
    }
    return true;
}

bool BbifReader::readChapterStart(unsigned long chapterIndex, BbifIndexRecord *out) const
{
    unsigned long first = 0;
    unsigned long count = 0;
    if (out == 0 || !findChapterRange(chapterIndex, &first, &count) || count == 0) {
        return false;
    }
    return readIndexRecord(first, out);
}

bool BbifReader::readWindowIndex(unsigned long firstBlock, unsigned long blockCount,
                                 unsigned long centerChunk, bool (*cancel)(void *),
                                 void *cancelContext, std::vector<BbifIndexRecord> *out) const
{
    if (!m_open || out == 0) {
        return false;
    }
    out->clear();
    if (blockCount == 0 || firstBlock >= m_indexHeader.recordCount ||
        blockCount > m_indexHeader.recordCount - firstBlock) {
        return false;
    }
    const unsigned long minChunk = centerChunk > 0 ? centerChunk - 1 : 0UL;
    const unsigned long maxChunk = centerChunk + 1;
    const unsigned long end = firstBlock + blockCount;

    // Lower bound: first block of the range whose chunk id is >= minChunk.
    unsigned long lo = firstBlock;
    unsigned long hi = end;
    while (lo < hi) {
        if (cancel != 0 && cancel(cancelContext)) {
            return false;
        }
        const unsigned long mid = lo + (hi - lo) / 2;
        BbifIndexRecord rec;
        if (!readIndexRecord(mid, &rec)) {
            return false;
        }
        if (rec.chunkId < minChunk) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    const unsigned long first = lo;
    // Upper bound: first block after `first` whose chunk id is > maxChunk.
    hi = end;
    while (lo < hi) {
        if (cancel != 0 && cancel(cancelContext)) {
            return false;
        }
        const unsigned long mid = lo + (hi - lo) / 2;
        BbifIndexRecord rec;
        if (!readIndexRecord(mid, &rec)) {
            return false;
        }
        if (rec.chunkId <= maxChunk) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    // The window itself, in bounded pages.
    const std::size_t kPage = 128;
    for (unsigned long pos = first; pos < lo; pos += static_cast<unsigned long>(kPage)) {
        if (cancel != 0 && cancel(cancelContext)) {
            out->clear();
            return false;
        }
        std::vector<BbifIndexRecord> page;
        const unsigned long left = lo - pos;
        if (!readIndexPage(pos, left < kPage ? static_cast<std::size_t>(left) : kPage, &page)) {
            out->clear();
            return false;
        }
        out->insert(out->end(), page.begin(), page.end());
    }
    return true;
}

bool BbifReader::readChunkAt(unsigned long long chunkFileOffset, BbifChunkHeader *outHeader,
                             std::vector<BbifBlockData> *outBlocks) const
{
    if (!m_open || chunkFileOffset < kBbifHeaderBytes) {
        return false;
    }
    unsigned char hdrBuf[kBbifChunkHeaderBytes];
    if (!m_content->readAt(chunkFileOffset, kBbifChunkHeaderBytes, hdrBuf)) {
        return false;
    }
    BbifChunkHeader hdr;
    if (!decodeChunkHeader(hdrBuf, &hdr)) {
        return false;
    }
    std::vector<unsigned char> payload(static_cast<std::size_t>(hdr.payloadBytes));
    if (!payload.empty() &&
        !m_content->readAt(chunkFileOffset + kBbifChunkHeaderBytes, payload.size(), &payload[0])) {
        return false;
    }
    const unsigned long actualCrc = payload.empty() ? 0UL : bbifCrc32(&payload[0], payload.size());
    if (actualCrc != hdr.payloadCrc32) {
        return false;
    }
    if (outHeader != 0) {
        *outHeader = hdr;
    }
    if (outBlocks != 0) {
        outBlocks->clear();
        outBlocks->reserve(static_cast<std::size_t>(hdr.blockCount));
        std::size_t pos = 0;
        for (unsigned long i = 0; i < hdr.blockCount; ++i) {
            if (pos >= payload.size()) {
                outBlocks->clear();
                return false;
            }
            BbifBlockData block;
            std::size_t consumed = 0;
            if (!decodeBlockPayload(&payload[pos], payload.size() - pos, &consumed,
                                    hdr.chapterIndex, &block)) {
                outBlocks->clear();
                return false;
            }
            pos += consumed;
            outBlocks->push_back(block);
        }
        if (pos != payload.size()) {
            outBlocks->clear();
            return false;
        }
    }
    return true;
}

bool BbifReader::readBlock(unsigned long blockId, BbifBlockData *outBlock) const
{
    if (!m_open || outBlock == 0) {
        return false;
    }
    BbifIndexRecord rec;
    if (!readIndexRecord(blockId, &rec)) {
        return false;
    }
    BbifChunkHeader hdr;
    std::vector<BbifBlockData> blocks;
    if (!readChunkAt(rec.chunkFileOffset, &hdr, &blocks) || hdr.chunkId != rec.chunkId) {
        return false;
    }
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].blockId == blockId) {
            *outBlock = blocks[i];
            return true;
        }
    }
    return false;
}

bool BbifReader::verifyAllIntegrity() const
{
    if (!m_open) {
        return false;
    }
    const std::size_t kPageSize = 128;
    for (unsigned long base = 0; base < m_indexHeader.recordCount; base += kPageSize) {
        std::vector<BbifIndexRecord> page;
        if (!readIndexPage(base, kPageSize, &page)) {
            return false;
        }
    }

    unsigned long long offset = kBbifHeaderBytes;
    unsigned long blocksSeen = 0;
    for (unsigned long c = 0; c < m_contentHeader.chunkCount; ++c) {
        BbifChunkHeader hdr;
        std::vector<BbifBlockData> blocks;
        if (!readChunkAt(offset, &hdr, &blocks) || hdr.chunkId != c) {
            return false;
        }
        blocksSeen += hdr.blockCount;
        offset += static_cast<unsigned long long>(kBbifChunkHeaderBytes) +
                  static_cast<unsigned long long>(hdr.payloadBytes);
    }
    return offset == m_content->size() && blocksSeen == m_contentHeader.totalBlocks;
}

} // namespace core
} // namespace berryreader

#include "bbifwriter.h"

#include <algorithm>

#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

std::size_t clampChunkBytes(std::size_t value)
{
    if (value < kMinBbifChunkTextBytes) {
        return kMinBbifChunkTextBytes;
    }
    if (value > kMaxBbifChunkHardBytes) {
        return kMaxBbifChunkHardBytes;
    }
    return value;
}

std::size_t clampBlockBytes(std::size_t value)
{
    const std::size_t kMinBlock = 1024;
    if (value < kMinBlock) {
        return kMinBlock;
    }
    if (value > kMaxBlockTextBytes) {
        return kMaxBlockTextBytes;
    }
    return value;
}

void collectSliceRuns(const BbifBlockData &src, std::size_t sliceStart, std::size_t sliceEnd,
                      std::vector<BbifInlineRun> *out)
{
    for (std::size_t i = 0; i < src.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = src.inlineRuns[i];
        const std::size_t runStart = static_cast<std::size_t>(r.byteOffset);
        const std::size_t runEnd = runStart + static_cast<std::size_t>(r.byteLength);
        if (runEnd <= sliceStart || runStart >= sliceEnd) {
            continue;
        }
        const std::size_t clippedStart = std::max(runStart, sliceStart);
        const std::size_t clippedEnd = std::min(runEnd, sliceEnd);
        BbifInlineRun copy = r;
        copy.byteOffset = static_cast<unsigned long>(clippedStart - sliceStart);
        copy.byteLength = static_cast<unsigned long>(clippedEnd - clippedStart);
        out->push_back(copy);
    }
}

void collectSliceAnchors(const BbifBlockData &src, unsigned long cpStart, unsigned long cpEnd,
                         bool isLastSlice, std::vector<BbifBlockAnchor> *out)
{
    for (std::size_t i = 0; i < src.anchors.size(); ++i) {
        const BbifBlockAnchor &a = src.anchors[i];
        const bool inSlice = isLastSlice
            ? (a.codepointOffset >= cpStart && a.codepointOffset <= cpEnd)
            : (a.codepointOffset >= cpStart && a.codepointOffset < cpEnd);
        if (inSlice) {
            out->push_back(BbifBlockAnchor(a.id, a.codepointOffset - cpStart));
        }
    }
}

} // namespace

bool BbifMemorySink::writeContent(const unsigned char *data, std::size_t size)
{
    contentBin.insert(contentBin.end(), data, data + size);
    return true;
}

bool BbifMemorySink::writeContentHeaderAtStart(const unsigned char header[kBbifHeaderBytes])
{
    if (contentBin.size() < kBbifHeaderBytes) {
        return false;
    }
    for (std::size_t i = 0; i < kBbifHeaderBytes; ++i) {
        contentBin[i] = header[i];
    }
    return true;
}

bool BbifMemorySink::writeIndex(const unsigned char *data, std::size_t size)
{
    contentIdx.insert(contentIdx.end(), data, data + size);
    return true;
}

bool BbifMemorySink::writeIndexHeaderAtStart(const unsigned char header[kBbifIndexHeaderBytes])
{
    if (contentIdx.size() < kBbifIndexHeaderBytes) {
        return false;
    }
    for (std::size_t i = 0; i < kBbifIndexHeaderBytes; ++i) {
        contentIdx[i] = header[i];
    }
    return true;
}

bool BbifMemorySink::writeStyles(const unsigned char *data, std::size_t size)
{
    stylesBin.assign(data, data + size);
    return true;
}

BbifWriter::BbifWriter(BbifWriteSink *sink, std::size_t targetChunkBytes, std::size_t maxBlockBytes)
    : m_sink(sink)
    , m_targetChunkBytes(clampChunkBytes(targetChunkBytes))
    , m_maxBlockBytes(clampBlockBytes(maxBlockBytes))
    , m_payloadLimit(0)
    , m_error(kBbifWriteOk)
    , m_begun(false)
    , m_finished(false)
    , m_failed(false)
    , m_currentChapter(0)
    , m_hasChapter(false)
    , m_chapterCount(0)
    , m_chapterCumCodepoints(0)
    , m_chunkCount(0)
    , m_totalBlocks(0)
    , m_currentChunkOffset(kBbifHeaderBytes)
    , m_chunkBlockCount(0)
    , m_chunkTextBytes(0)
{
    // Four times the text target (256 KiB for the default 64 KiB), never above the reader's limit:
    // a chunk of mostly metadata (image blocks, many runs) is then about as heavy to read as one
    // of text.
    m_payloadLimit = std::min(m_targetChunkBytes * 4, kMaxBbifChunkPayloadBytes);
}

bool BbifWriter::fail(BbifWriteError error, bool fatal)
{
    m_error = error;
    if (fatal) {
        m_failed = true;
    }
    return false;
}

bool BbifWriter::begin()
{
    if (m_sink == 0 || m_begun) {
        return fail(kBbifWriteState, false);
    }
    unsigned char contentHdr[kBbifHeaderBytes];
    encodeContentHeader(BbifContentHeader(), contentHdr);
    unsigned char indexHdr[kBbifIndexHeaderBytes];
    encodeIndexHeader(BbifIndexHeader(), indexHdr);
    if (!m_sink->writeContent(contentHdr, kBbifHeaderBytes) ||
        !m_sink->writeIndex(indexHdr, kBbifIndexHeaderBytes)) {
        return fail(kBbifWriteSink, true);
    }
    m_begun = true;
    m_currentChunkOffset = kBbifHeaderBytes;
    // Style 0 is always the plain style: blocks are written with the default styleId 0, so the
    // first inline style of a book (a first <b>) must never be the one that takes id 0 and makes
    // every plain block bold. addStyle(plain) later de-duplicates to this entry.
    if (m_styles.empty()) {
        m_styles.push_back(BbifStyleEntry());
    }
    return true;
}

unsigned long BbifWriter::addStyle(const BbifStyleEntry &style)
{
    // One copy for the whole scan: a full table (65,535 entries) makes this loop hot.
    BbifStyleEntry candidate = style;
    for (std::size_t i = 0; i < m_styles.size(); ++i) {
        candidate.styleId = m_styles[i].styleId;
        if (m_styles[i] == candidate) {
            return m_styles[i].styleId;
        }
    }
    if (m_styles.size() >= kMaxBbifStyles) {
        return 0UL;
    }
    BbifStyleEntry stored = style;
    stored.styleId = static_cast<unsigned long>(m_styles.size());
    m_styles.push_back(stored);
    return stored.styleId;
}

bool BbifWriter::beginChapter(unsigned long chapterIndex)
{
    if (!m_begun || m_finished || m_failed || chapterIndex >= kMaxBbifChapters) {
        return fail(kBbifWriteState, false);
    }
    if (m_hasChapter && chapterIndex != m_currentChapter + 1) {
        return fail(kBbifWriteState, false);
    }
    if (!m_hasChapter && chapterIndex != 0) {
        return fail(kBbifWriteState, false);
    }
    if (!flushChunk()) {
        return false;
    }
    m_hasChapter = true;
    m_currentChapter = chapterIndex;
    m_chapterCount = chapterIndex + 1;
    m_chapterCumCodepoints = 0;
    return true;
}

bool BbifWriter::addBlock(const BbifBlockData &block,
                          std::vector<BbifWrittenAnchor> *emittedAnchors)
{
    if (!m_begun || !m_hasChapter || m_finished || m_failed) {
        return fail(kBbifWriteState, false);
    }
    // What can never be written is refused before a byte is produced, so the writer stays usable.
    for (std::size_t i = 0; i < block.anchors.size(); ++i) {
        if (block.anchors[i].id.empty() || block.anchors[i].id.size() > 256) {
            return fail(kBbifWriteBlockLimit, false);
        }
    }
    for (std::size_t i = 0; i < block.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = block.inlineRuns[i];
        if (r.byteOffset > block.text.size() || r.byteLength > block.text.size() - r.byteOffset) {
            return fail(kBbifWriteBlockLimit, false);
        }
    }
    if (block.type == kBbifBlockImage && block.text.size() > m_maxBlockBytes) {
        // An image must not be repeated for every slice of its alt text: keep the image once and
        // cut the alt text at a grapheme boundary (flagged as degraded, never silent).
        std::size_t cut = clampToClusterBoundary(block.text, m_maxBlockBytes);
        if (cut == 0 || cut > m_maxBlockBytes) {
            cut = m_maxBlockBytes;
        }
        BbifBlockData trimmed = block;
        trimmed.text = block.text.substr(0, cut);
        trimmed.flags |= kBlockDegraded;
        trimmed.inlineRuns.clear();
        collectSliceRuns(block, 0, cut, &trimmed.inlineRuns);
        return addBlock(trimmed, emittedAnchors);
    }
    const bool tooBig = block.text.size() > m_maxBlockBytes;
    const bool tooManyRuns = block.inlineRuns.size() > kMaxBbifInlineRunsPerBlock;
    const bool tooManyAnchors = block.anchors.size() > kMaxBbifAnchorsPerBlock;
    if (!tooBig && !tooManyRuns && !tooManyAnchors &&
        bbifBlockEncodedSize(block) <= kMaxBbifChunkPayloadBytes) {
        return emitSingleBlock(block, emittedAnchors);
    }
    // Oversized text goes in slices of the block limit; too much metadata splits the text in half
    // and tries again on each half. A block with no text left to split cannot be represented, and
    // an image is never repeated for every slice.
    if (block.type == kBbifBlockImage) {
        return fail(kBbifWriteBlockLimit, false);
    }
    const std::size_t sliceBytes = tooBig ? m_maxBlockBytes : block.text.size() / 2;
    if (sliceBytes == 0) {
        return fail(kBbifWriteBlockLimit, false);
    }
    return splitAndAdd(block, sliceBytes, emittedAnchors);
}

bool BbifWriter::splitAndAdd(const BbifBlockData &block, std::size_t sliceBytes,
                             std::vector<BbifWrittenAnchor> *emittedAnchors)
{
    // Split oversized paragraphs safely at grapheme cluster boundaries with kBlockContinuation.
    std::size_t pos = 0;
    unsigned long cpOffset = 0;
    bool first = true;
    while (pos < block.text.size()) {
        std::size_t end = block.text.size();
        if (end - pos > sliceBytes) {
            end = clampToClusterBoundary(block.text, pos + sliceBytes);
            if (end <= pos) {
                end = nextClusterBoundary(block.text, pos);
            }
            if (end <= pos) {
                end = pos + 1;
            }
        }
        if (first && end >= block.text.size()) {
            // One grapheme cluster holds all the text: halving does not reduce the metadata.
            return fail(kBbifWriteBlockLimit, false);
        }
        const bool isLast = (end >= block.text.size());
        BbifBlockData slice;
        slice.type = block.type;
        slice.flags = first ? block.flags : (block.flags | kBlockContinuation);
        slice.styleId = block.styleId;
        slice.resourceId = block.resourceId;
        slice.text = block.text.substr(pos, end - pos);
        const unsigned long sliceCps = static_cast<unsigned long>(codepointCount(slice.text));
        slice.codepointCount = sliceCps;
        collectSliceRuns(block, pos, end, &slice.inlineRuns);
        collectSliceAnchors(block, cpOffset, cpOffset + sliceCps, isLast, &slice.anchors);

        if (!addBlock(slice, emittedAnchors)) {
            // A slice after the first one failing leaves part of the block in the output: the
            // writer is then unusable (the build fails) instead of keeping a block with a hole.
            if (!first) {
                m_failed = true;
            }
            return false;
        }
        pos = end;
        cpOffset += sliceCps;
        first = false;
    }
    return true;
}

bool BbifWriter::emitSingleBlock(const BbifBlockData &block,
                                 std::vector<BbifWrittenAnchor> *emittedAnchors)
{
    if (m_totalBlocks >= kMaxBlocksPerBook) {
        return fail(kBbifWriteTooManyBlocks, true);
    }

    BbifBlockData stored = block;
    stored.blockId = m_totalBlocks;
    stored.chapterIndex = m_currentChapter;
    stored.codepointCount = stored.type == kBbifBlockImage
        ? 0UL
        : static_cast<unsigned long>(codepointCount(stored.text));

    // Encoded on its own first: the exact size decides whether the open chunk can take it, and a
    // block that cannot be encoded leaves the chunk untouched.
    std::vector<unsigned char> encoded;
    unsigned long textOffsetInBlock = 0;
    if (!encodeBlockPayload(stored, &encoded, &textOffsetInBlock)) {
        return fail(kBbifWriteBlockLimit, false);
    }
    if (m_chunkBlockCount > 0 &&
        (m_chunkTextBytes + stored.text.size() > m_targetChunkBytes ||
         m_chunkPayload.size() + encoded.size() > m_payloadLimit)) {
        if (!flushChunk()) {
            return false;
        }
    }
    const unsigned long textOffset =
        static_cast<unsigned long>(m_chunkPayload.size()) + textOffsetInBlock;
    m_chunkPayload.insert(m_chunkPayload.end(), encoded.begin(), encoded.end());

    BbifIndexRecord rec;
    rec.chapterIndex = m_currentChapter;
    rec.blockId = stored.blockId;
    rec.chunkId = m_chunkCount;
    rec.chunkFileOffset = m_currentChunkOffset;
    rec.textByteOffset = textOffset;
    rec.textByteLen = static_cast<unsigned long>(stored.text.size());
    rec.codepointCount = stored.codepointCount;
    rec.cumCodepoints = m_chapterCumCodepoints;
    rec.styleId = stored.styleId;
    rec.resourceId = stored.resourceId;

    unsigned char recBuf[kBbifIndexRecordBytes];
    encodeIndexRecord(rec, recBuf);
    m_chunkIndexBytes.insert(m_chunkIndexBytes.end(), recBuf, recBuf + kBbifIndexRecordBytes);

    if (emittedAnchors != 0) {
        for (std::size_t i = 0; i < stored.anchors.size(); ++i) {
            BbifWrittenAnchor a;
            a.chapterIndex = m_currentChapter;
            a.id = stored.anchors[i].id;
            a.blockId = stored.blockId;
            a.codepointOffset = stored.anchors[i].codepointOffset;
            emittedAnchors->push_back(a);
        }
    }

    m_chapterCumCodepoints += stored.codepointCount;
    ++m_totalBlocks;
    ++m_chunkBlockCount;
    m_chunkTextBytes += stored.text.size();
    return true;
}

bool BbifWriter::flushChunk()
{
    if (m_chunkBlockCount == 0) {
        return true;
    }
    BbifChunkHeader hdr;
    hdr.chunkId = m_chunkCount;
    hdr.chapterIndex = m_currentChapter;
    hdr.blockCount = m_chunkBlockCount;
    hdr.payloadBytes = static_cast<unsigned long>(m_chunkPayload.size());
    hdr.textBytes = static_cast<unsigned long>(m_chunkTextBytes);
    hdr.payloadCrc32 = m_chunkPayload.empty()
        ? 0UL
        : bbifCrc32(&m_chunkPayload[0], m_chunkPayload.size());

    unsigned char hdrBuf[kBbifChunkHeaderBytes];
    encodeChunkHeader(hdr, hdrBuf);
    if (!m_sink->writeContent(hdrBuf, kBbifChunkHeaderBytes) ||
        (!m_chunkPayload.empty() &&
         !m_sink->writeContent(&m_chunkPayload[0], m_chunkPayload.size())) ||
        (!m_chunkIndexBytes.empty() &&
         !m_sink->writeIndex(&m_chunkIndexBytes[0], m_chunkIndexBytes.size()))) {
        return fail(kBbifWriteSink, true);
    }
    m_currentChunkOffset += static_cast<unsigned long long>(kBbifChunkHeaderBytes) +
                            static_cast<unsigned long long>(m_chunkPayload.size());
    ++m_chunkCount;
    m_chunkBlockCount = 0;
    m_chunkTextBytes = 0;
    m_chunkPayload.clear();
    m_chunkIndexBytes.clear();
    return true;
}

bool BbifWriter::finish()
{
    if (!m_begun || m_finished || m_failed) {
        return fail(kBbifWriteState, false);
    }
    if (!flushChunk()) {
        return false;
    }

    std::vector<unsigned char> stylesData;
    if (!encodeStylesTable(m_styles, &stylesData)) {
        return fail(kBbifWriteBlockLimit, true);
    }
    if (!m_sink->writeStyles(&stylesData[0], stylesData.size())) {
        return fail(kBbifWriteSink, true);
    }

    BbifContentHeader chdr;
    chdr.chunkCount = m_chunkCount;
    chdr.totalBlocks = m_totalBlocks;
    unsigned char chdrBuf[kBbifHeaderBytes];
    encodeContentHeader(chdr, chdrBuf);

    BbifIndexHeader ihdr;
    ihdr.recordCount = m_totalBlocks;
    ihdr.chapterCount = m_chapterCount;
    unsigned char ihdrBuf[kBbifIndexHeaderBytes];
    encodeIndexHeader(ihdr, ihdrBuf);

    if (!m_sink->writeContentHeaderAtStart(chdrBuf) ||
        !m_sink->writeIndexHeaderAtStart(ihdrBuf)) {
        return fail(kBbifWriteSink, true);
    }
    m_finished = true;
    return true;
}

} // namespace core
} // namespace berryreader

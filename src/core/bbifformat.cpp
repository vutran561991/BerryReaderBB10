#include "bbifformat.h"

namespace berryreader {
namespace core {

const char kBbifMagic[4] = { 'B', 'B', 'I', 'F' };
const char kBbifIndexMagic[4] = { 'B', 'I', 'D', 'X' };
const char kBbifStylesMagic[4] = { 'B', 'S', 'T', 'Y' };
const char *const kOffsetUnitCodepoint = "codepoint";

namespace {

const unsigned long kCrc32Poly = 0xEDB88320UL;

bool magicEquals(const unsigned char *data, const char expected[4])
{
    return data[0] == static_cast<unsigned char>(expected[0]) &&
           data[1] == static_cast<unsigned char>(expected[1]) &&
           data[2] == static_cast<unsigned char>(expected[2]) &&
           data[3] == static_cast<unsigned char>(expected[3]);
}

void writeMagic(unsigned char *dst, const char src[4])
{
    dst[0] = static_cast<unsigned char>(src[0]);
    dst[1] = static_cast<unsigned char>(src[1]);
    dst[2] = static_cast<unsigned char>(src[2]);
    dst[3] = static_cast<unsigned char>(src[3]);
}

} // namespace

BbifStyleEntry::BbifStyleEntry()
    : styleId(0), textAlign(kBbifAlignInherit), fontWeight(0), fontStyle(0)
    , textDecoration(0), listStyle(0), marginTopEm100(0), marginBottomEm100(0)
    , marginLeftEm100(0), textIndentEm100(0), fontSizePct(0), lineHeightPct(0)
{
}

bool BbifStyleEntry::operator==(const BbifStyleEntry &o) const
{
    return styleId == o.styleId && textAlign == o.textAlign && fontWeight == o.fontWeight &&
           fontStyle == o.fontStyle && textDecoration == o.textDecoration &&
           listStyle == o.listStyle && marginTopEm100 == o.marginTopEm100 &&
           marginBottomEm100 == o.marginBottomEm100 && marginLeftEm100 == o.marginLeftEm100 &&
           textIndentEm100 == o.textIndentEm100 && fontSizePct == o.fontSizePct &&
           lineHeightPct == o.lineHeightPct;
}

BbifInlineRun::BbifInlineRun()
    : byteOffset(0), byteLength(0), styleId(0), flags(0)
    , targetChapterIndex(kBbifNoChapter), targetBlockId(kBbifNoBlock), targetCodepointOffset(0)
{
}

BbifBlockData::BbifBlockData()
    : blockId(0), chapterIndex(0), type(kBbifBlockParagraph), flags(0)
    , styleId(0), resourceId(kBbifNoResource), codepointCount(0)
{
}

BbifContentHeader::BbifContentHeader()
    : version(kBbifVersion), headerBytes(static_cast<unsigned int>(kBbifHeaderBytes))
    , chunkCount(0), totalBlocks(0), flags(kBbifFlagCodepointOffsets), headerCrc32(0)
{
}

BbifChunkHeader::BbifChunkHeader()
    : chunkId(0), chapterIndex(0), blockCount(0), payloadBytes(0), textBytes(0), payloadCrc32(0)
{
}

BbifIndexHeader::BbifIndexHeader()
    : version(kBbifVersion), recordBytes(static_cast<unsigned int>(kBbifIndexRecordBytes))
    , recordCount(0), chapterCount(0), flags(kBbifFlagCodepointOffsets), headerCrc32(0)
{
}

BbifIndexRecord::BbifIndexRecord()
    : chapterIndex(0), blockId(0), chunkId(0), chunkFileOffset(0), textByteOffset(0)
    , textByteLen(0), codepointCount(0), cumCodepoints(0), styleId(0)
    , resourceId(kBbifNoResource), recordCrc32(0)
{
}

unsigned long bbifCrc32Update(unsigned long seed, const unsigned char *data, std::size_t length)
{
    unsigned long crc = seed ^ 0xFFFFFFFFUL;
    for (std::size_t i = 0; i < length; ++i) {
        crc ^= static_cast<unsigned long>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1UL) ? ((crc >> 1) ^ kCrc32Poly) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

unsigned long bbifCrc32(const unsigned char *data, std::size_t length)
{
    return (data == 0 || length == 0) ? 0UL : bbifCrc32Update(0UL, data, length);
}

unsigned int bbifReadU16(const unsigned char *p)
{
    return static_cast<unsigned int>(p[0]) | (static_cast<unsigned int>(p[1]) << 8);
}

int bbifReadI16(const unsigned char *p)
{
    const unsigned int u = bbifReadU16(p);
    return (u & 0x8000U) ? static_cast<int>(u) - 65536 : static_cast<int>(u);
}

unsigned long bbifReadU32(const unsigned char *p)
{
    return static_cast<unsigned long>(p[0]) | (static_cast<unsigned long>(p[1]) << 8) |
           (static_cast<unsigned long>(p[2]) << 16) | (static_cast<unsigned long>(p[3]) << 24);
}

unsigned long long bbifReadU64(const unsigned char *p)
{
    const unsigned long lo = bbifReadU32(p);
    const unsigned long hi = bbifReadU32(p + 4);
    return static_cast<unsigned long long>(lo) | (static_cast<unsigned long long>(hi) << 32);
}

void bbifWriteU16(unsigned char *p, unsigned int v)
{
    p[0] = static_cast<unsigned char>(v & 0xFFU);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFFU);
}

void bbifWriteI16(unsigned char *p, int v)
{
    bbifWriteU16(p, static_cast<unsigned int>(v) & 0xFFFFU);
}

void bbifWriteU32(unsigned char *p, unsigned long v)
{
    p[0] = static_cast<unsigned char>(v & 0xFFUL);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFFUL);
    p[2] = static_cast<unsigned char>((v >> 16) & 0xFFUL);
    p[3] = static_cast<unsigned char>((v >> 24) & 0xFFUL);
}

void bbifWriteU64(unsigned char *p, unsigned long long v)
{
    bbifWriteU32(p, static_cast<unsigned long>(v & 0xFFFFFFFFULL));
    bbifWriteU32(p + 4, static_cast<unsigned long>((v >> 32) & 0xFFFFFFFFULL));
}

bool isValidBbifBlockType(unsigned int raw)
{
    return raw >= static_cast<unsigned int>(kBbifBlockParagraph) &&
           raw <= static_cast<unsigned int>(kBbifBlockTableFallbackNotice);
}

void encodeContentHeader(const BbifContentHeader &header, unsigned char out[kBbifHeaderBytes])
{
    writeMagic(out, kBbifMagic);
    bbifWriteU16(out + 4, header.version);
    bbifWriteU16(out + 6, header.headerBytes);
    bbifWriteU32(out + 8, header.chunkCount);
    bbifWriteU32(out + 12, header.totalBlocks);
    bbifWriteU32(out + 16, header.flags);
    bbifWriteU32(out + 20, bbifCrc32(out, 20));
}

bool decodeContentHeader(const unsigned char in[kBbifHeaderBytes], BbifContentHeader *out)
{
    if (!magicEquals(in, kBbifMagic)) {
        return false;
    }
    const unsigned int ver = bbifReadU16(in + 4);
    const unsigned int hbytes = bbifReadU16(in + 6);
    const unsigned long chunks = bbifReadU32(in + 8);
    const unsigned long blocks = bbifReadU32(in + 12);
    const unsigned long flags = bbifReadU32(in + 16);
    const unsigned long crc = bbifReadU32(in + 20);
    if (ver != kBbifVersion || hbytes != kBbifHeaderBytes || crc != bbifCrc32(in, 20) ||
        blocks > kMaxBlocksPerBook || chunks > kMaxBlocksPerBook) {
        return false;
    }
    if (out != 0) {
        out->version = ver;
        out->headerBytes = hbytes;
        out->chunkCount = chunks;
        out->totalBlocks = blocks;
        out->flags = flags;
        out->headerCrc32 = crc;
    }
    return true;
}

void encodeChunkHeader(const BbifChunkHeader &header, unsigned char out[kBbifChunkHeaderBytes])
{
    bbifWriteU32(out, header.chunkId);
    bbifWriteU32(out + 4, header.chapterIndex);
    bbifWriteU32(out + 8, header.blockCount);
    bbifWriteU32(out + 12, header.payloadBytes);
    bbifWriteU32(out + 16, header.textBytes);
    bbifWriteU32(out + 20, header.payloadCrc32);
}

bool decodeChunkHeader(const unsigned char in[kBbifChunkHeaderBytes], BbifChunkHeader *out)
{
    const unsigned long cid = bbifReadU32(in);
    const unsigned long chap = bbifReadU32(in + 4);
    const unsigned long bcount = bbifReadU32(in + 8);
    const unsigned long pbytes = bbifReadU32(in + 12);
    const unsigned long tbytes = bbifReadU32(in + 16);
    const unsigned long crc = bbifReadU32(in + 20);
    if (chap >= kMaxBbifChapters || bcount == 0 || bcount > kMaxBlocksPerBook ||
        tbytes > kMaxBbifChunkHardBytes || pbytes > kMaxBbifChunkPayloadBytes) {
        return false;
    }
    if (out != 0) {
        out->chunkId = cid;
        out->chapterIndex = chap;
        out->blockCount = bcount;
        out->payloadBytes = pbytes;
        out->textBytes = tbytes;
        out->payloadCrc32 = crc;
    }
    return true;
}

void encodeIndexHeader(const BbifIndexHeader &header, unsigned char out[kBbifIndexHeaderBytes])
{
    writeMagic(out, kBbifIndexMagic);
    bbifWriteU16(out + 4, header.version);
    bbifWriteU16(out + 6, header.recordBytes);
    bbifWriteU32(out + 8, header.recordCount);
    bbifWriteU32(out + 12, header.chapterCount);
    bbifWriteU32(out + 16, header.flags);
    bbifWriteU32(out + 20, bbifCrc32(out, 20));
}

bool decodeIndexHeader(const unsigned char in[kBbifIndexHeaderBytes], BbifIndexHeader *out)
{
    if (!magicEquals(in, kBbifIndexMagic)) {
        return false;
    }
    const unsigned int ver = bbifReadU16(in + 4);
    const unsigned int rbytes = bbifReadU16(in + 6);
    const unsigned long rcount = bbifReadU32(in + 8);
    const unsigned long ccount = bbifReadU32(in + 12);
    const unsigned long flags = bbifReadU32(in + 16);
    const unsigned long crc = bbifReadU32(in + 20);
    if (ver != kBbifVersion || rbytes != kBbifIndexRecordBytes || crc != bbifCrc32(in, 20) ||
        rcount > kMaxBlocksPerBook || ccount > kMaxBbifChapters) {
        return false;
    }
    if (out != 0) {
        out->version = ver;
        out->recordBytes = rbytes;
        out->recordCount = rcount;
        out->chapterCount = ccount;
        out->flags = flags;
        out->headerCrc32 = crc;
    }
    return true;
}

void encodeIndexRecord(const BbifIndexRecord &rec, unsigned char out[kBbifIndexRecordBytes])
{
    bbifWriteU32(out, rec.chapterIndex);
    bbifWriteU32(out + 4, rec.blockId);
    bbifWriteU32(out + 8, rec.chunkId);
    bbifWriteU64(out + 12, rec.chunkFileOffset);
    bbifWriteU32(out + 20, rec.textByteOffset);
    bbifWriteU32(out + 24, rec.textByteLen);
    bbifWriteU32(out + 28, rec.codepointCount);
    bbifWriteU32(out + 32, rec.cumCodepoints);
    bbifWriteU32(out + 36, rec.styleId);
    bbifWriteU32(out + 40, rec.resourceId);
    bbifWriteU32(out + 44, bbifCrc32(out, 44));
}

bool decodeIndexRecord(const unsigned char in[kBbifIndexRecordBytes], BbifIndexRecord *out)
{
    const unsigned long crc = bbifReadU32(in + 44);
    if (crc != bbifCrc32(in, 44)) {
        return false;
    }
    const unsigned long chap = bbifReadU32(in);
    const unsigned long bid = bbifReadU32(in + 4);
    const unsigned long tlen = bbifReadU32(in + 24);
    if (chap >= kMaxBbifChapters || bid >= kMaxBlocksPerBook || tlen > kMaxBlockTextBytes) {
        return false;
    }
    if (out != 0) {
        out->chapterIndex = chap;
        out->blockId = bid;
        out->chunkId = bbifReadU32(in + 8);
        out->chunkFileOffset = bbifReadU64(in + 12);
        out->textByteOffset = bbifReadU32(in + 20);
        out->textByteLen = tlen;
        out->codepointCount = bbifReadU32(in + 28);
        out->cumCodepoints = bbifReadU32(in + 32);
        out->styleId = bbifReadU32(in + 36);
        out->resourceId = bbifReadU32(in + 40);
        out->recordCrc32 = crc;
    }
    return true;
}

} // namespace core
} // namespace berryreader

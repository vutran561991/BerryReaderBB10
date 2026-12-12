// Style table and block payload codecs for bbifformat.h (split out of bbifformat.cpp to
// keep both files under 300 lines). Standard C++03 only.

#include "bbifformat.h"

#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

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

void appendU16(std::vector<unsigned char> *out, unsigned int v)
{
    unsigned char buf[2];
    bbifWriteU16(buf, v);
    out->insert(out->end(), buf, buf + 2);
}

void appendU32(std::vector<unsigned char> *out, unsigned long v)
{
    unsigned char buf[4];
    bbifWriteU32(buf, v);
    out->insert(out->end(), buf, buf + 4);
}

} // namespace

bool encodeStylesTable(const std::vector<BbifStyleEntry> &styles, std::vector<unsigned char> *out)
{
    if (out == 0 || styles.size() > kMaxBbifStyles) {
        return false;
    }
    out->assign(kBbifStylesHeaderBytes + styles.size() * kBbifStyleRecordBytes, 0);
    unsigned char *dst = &(*out)[0];
    writeMagic(dst, kBbifStylesMagic);
    bbifWriteU16(dst + 4, kBbifVersion);
    bbifWriteU16(dst + 6, static_cast<unsigned int>(kBbifStyleRecordBytes));
    bbifWriteU32(dst + 8, static_cast<unsigned long>(styles.size()));
    for (std::size_t i = 0; i < styles.size(); ++i) {
        const BbifStyleEntry &s = styles[i];
        unsigned char *rec = dst + kBbifStylesHeaderBytes + i * kBbifStyleRecordBytes;
        bbifWriteU32(rec, s.styleId);
        rec[4] = s.textAlign;
        rec[5] = s.fontWeight;
        rec[6] = s.fontStyle;
        rec[7] = s.textDecoration;
        rec[8] = s.listStyle;
        bbifWriteI16(rec + 12, s.marginTopEm100);
        bbifWriteI16(rec + 14, s.marginBottomEm100);
        bbifWriteI16(rec + 16, s.marginLeftEm100);
        bbifWriteI16(rec + 18, s.textIndentEm100);
        bbifWriteU16(rec + 20, s.fontSizePct);
        bbifWriteU16(rec + 22, s.lineHeightPct);
    }
    const unsigned long crc = styles.empty()
        ? 0UL
        : bbifCrc32(dst + kBbifStylesHeaderBytes, styles.size() * kBbifStyleRecordBytes);
    bbifWriteU32(dst + 12, crc);
    return true;
}

bool decodeStylesTable(const unsigned char *data, std::size_t size,
                       std::vector<BbifStyleEntry> *out)
{
    if (data == 0 || size < kBbifStylesHeaderBytes || out == 0 || !magicEquals(data, kBbifStylesMagic)) {
        return false;
    }
    const unsigned int ver = bbifReadU16(data + 4);
    const unsigned int rbytes = bbifReadU16(data + 6);
    const unsigned long count = bbifReadU32(data + 8);
    const unsigned long crc = bbifReadU32(data + 12);
    if (ver != kBbifVersion || rbytes != kBbifStyleRecordBytes || count > kMaxBbifStyles) {
        return false;
    }
    const std::size_t expected =
        kBbifStylesHeaderBytes + static_cast<std::size_t>(count) * kBbifStyleRecordBytes;
    if (size != expected) {
        return false;
    }
    const unsigned long actualCrc = count == 0
        ? 0UL
        : bbifCrc32(data + kBbifStylesHeaderBytes,
                    static_cast<std::size_t>(count) * kBbifStyleRecordBytes);
    if (crc != actualCrc) {
        return false;
    }
    out->clear();
    out->resize(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
        const unsigned char *rec = data + kBbifStylesHeaderBytes + i * kBbifStyleRecordBytes;
        BbifStyleEntry &s = (*out)[i];
        s.styleId = bbifReadU32(rec);
        s.textAlign = rec[4];
        s.fontWeight = rec[5];
        s.fontStyle = rec[6];
        s.textDecoration = rec[7];
        s.listStyle = rec[8];
        s.marginTopEm100 = bbifReadI16(rec + 12);
        s.marginBottomEm100 = bbifReadI16(rec + 14);
        s.marginLeftEm100 = bbifReadI16(rec + 16);
        s.textIndentEm100 = bbifReadI16(rec + 18);
        s.fontSizePct = bbifReadU16(rec + 20);
        s.lineHeightPct = bbifReadU16(rec + 22);
    }
    return true;
}

std::size_t bbifBlockEncodedSize(const BbifBlockData &block)
{
    std::size_t size = kBbifBlockHeaderBytes + block.text.size() +
                       block.inlineRuns.size() * kBbifInlineRunBytes;
    for (std::size_t i = 0; i < block.anchors.size(); ++i) {
        size += 8 + block.anchors[i].id.size();
    }
    return size;
}

bool bbifBlockWithinLimits(const BbifBlockData &block)
{
    if (block.text.size() > kMaxBlockTextBytes ||
        block.inlineRuns.size() > kMaxBbifInlineRunsPerBlock ||
        block.anchors.size() > kMaxBbifAnchorsPerBlock) {
        return false;
    }
    for (std::size_t i = 0; i < block.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = block.inlineRuns[i];
        if (r.byteOffset > block.text.size() || r.byteLength > block.text.size() - r.byteOffset) {
            return false;
        }
    }
    for (std::size_t i = 0; i < block.anchors.size(); ++i) {
        const std::size_t len = block.anchors[i].id.size();
        if (len == 0 || len > 256) {
            return false;
        }
    }
    return true;
}

bool encodeBlockPayload(const BbifBlockData &block, std::vector<unsigned char> *out,
                        unsigned long *textOffsetInPayload)
{
    if (out == 0 || block.text.size() > kMaxBlockTextBytes ||
        block.inlineRuns.size() > kMaxBbifInlineRunsPerBlock ||
        block.anchors.size() > kMaxBbifAnchorsPerBlock) {
        return false;
    }
    const std::size_t startPos = out->size();
    unsigned int flags = block.flags;
    if (!block.inlineRuns.empty()) {
        flags |= kBlockHasInlineRuns;
    }
    if (!block.anchors.empty()) {
        flags |= kBlockHasAnchorIds;
    }
    const unsigned long cpCount = block.type == kBbifBlockImage
        ? 0UL
        : static_cast<unsigned long>(codepointCount(block.text));

    appendU32(out, block.blockId);
    out->push_back(static_cast<unsigned char>(block.type));
    out->push_back(0);
    appendU16(out, flags);
    appendU32(out, block.styleId);
    appendU32(out, block.resourceId);
    appendU32(out, static_cast<unsigned long>(block.text.size()));
    appendU32(out, cpCount);
    appendU16(out, static_cast<unsigned int>(block.inlineRuns.size()));
    appendU16(out, static_cast<unsigned int>(block.anchors.size()));

    if (textOffsetInPayload != 0) {
        *textOffsetInPayload = static_cast<unsigned long>(startPos + kBbifBlockHeaderBytes);
    }
    if (!block.text.empty()) {
        const unsigned char *tp = reinterpret_cast<const unsigned char *>(block.text.data());
        out->insert(out->end(), tp, tp + block.text.size());
    }
    for (std::size_t i = 0; i < block.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = block.inlineRuns[i];
        if (r.byteOffset > block.text.size() || r.byteLength > block.text.size() - r.byteOffset) {
            return false;
        }
        appendU32(out, r.byteOffset);
        appendU32(out, r.byteLength);
        appendU32(out, r.styleId);
        appendU16(out, r.flags);
        appendU16(out, r.targetChapterIndex);
        appendU32(out, r.targetBlockId);
        appendU32(out, r.targetCodepointOffset);
    }
    for (std::size_t i = 0; i < block.anchors.size(); ++i) {
        const BbifBlockAnchor &a = block.anchors[i];
        if (a.id.empty() || a.id.size() > 256) {
            return false;
        }
        appendU16(out, static_cast<unsigned int>(a.id.size()));
        appendU16(out, 0);
        appendU32(out, a.codepointOffset);
        const unsigned char *ap = reinterpret_cast<const unsigned char *>(a.id.data());
        out->insert(out->end(), ap, ap + a.id.size());
    }
    return true;
}

bool decodeBlockPayload(const unsigned char *data, std::size_t size, std::size_t *consumed,
                        unsigned long chapterIndex, BbifBlockData *out)
{
    if (data == 0 || size < kBbifBlockHeaderBytes || out == 0) {
        return false;
    }
    const unsigned long blockId = bbifReadU32(data);
    const unsigned int rawType = data[4];
    if (!isValidBbifBlockType(rawType) || blockId >= kMaxBlocksPerBook) {
        return false;
    }
    const unsigned int flags = bbifReadU16(data + 6);
    const unsigned long styleId = bbifReadU32(data + 8);
    const unsigned long resourceId = bbifReadU32(data + 12);
    const unsigned long textLen = bbifReadU32(data + 16);
    const unsigned long cpCount = bbifReadU32(data + 20);
    const unsigned int runCount = bbifReadU16(data + 24);
    const unsigned int anchorCount = bbifReadU16(data + 26);

    if (textLen > kMaxBlockTextBytes || runCount > kMaxBbifInlineRunsPerBlock ||
        anchorCount > kMaxBbifAnchorsPerBlock) {
        return false;
    }
    std::size_t pos = kBbifBlockHeaderBytes;
    if (textLen > size - pos) {
        return false;
    }
    out->blockId = blockId;
    out->chapterIndex = chapterIndex;
    out->type = static_cast<BbifBlockType>(rawType);
    out->flags = flags;
    out->styleId = styleId;
    out->resourceId = resourceId;
    out->codepointCount = cpCount;
    out->text.assign(reinterpret_cast<const char *>(data + pos), static_cast<std::size_t>(textLen));
    pos += static_cast<std::size_t>(textLen);

    const std::size_t runsBytes = static_cast<std::size_t>(runCount) * kBbifInlineRunBytes;
    if (runsBytes > size - pos) {
        return false;
    }
    out->inlineRuns.resize(runCount);
    for (unsigned int i = 0; i < runCount; ++i) {
        const unsigned char *rp = data + pos + static_cast<std::size_t>(i) * kBbifInlineRunBytes;
        BbifInlineRun &r = out->inlineRuns[i];
        r.byteOffset = bbifReadU32(rp);
        r.byteLength = bbifReadU32(rp + 4);
        r.styleId = bbifReadU32(rp + 8);
        r.flags = bbifReadU16(rp + 12);
        r.targetChapterIndex = bbifReadU16(rp + 14);
        r.targetBlockId = bbifReadU32(rp + 16);
        r.targetCodepointOffset = bbifReadU32(rp + 20);
        if (r.byteOffset > textLen || r.byteLength > textLen - r.byteOffset) {
            return false;
        }
    }
    pos += runsBytes;

    out->anchors.resize(anchorCount);
    for (unsigned int i = 0; i < anchorCount; ++i) {
        if (size - pos < 8) {
            return false;
        }
        const unsigned int idLen = bbifReadU16(data + pos);
        const unsigned long cp = bbifReadU32(data + pos + 4);
        pos += 8;
        if (idLen == 0 || idLen > 256 || idLen > size - pos) {
            return false;
        }
        out->anchors[i].id.assign(reinterpret_cast<const char *>(data + pos), idLen);
        out->anchors[i].codepointOffset = cp;
        pos += idLen;
    }
    if (consumed != 0) {
        *consumed = pos;
    }
    return true;
}

} // namespace core
} // namespace berryreader

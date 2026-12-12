#include "layoutcodec.h"

#include "bbifformat.h"
#include "layoutcodecinternal.h"

namespace berryreader {
namespace core {

namespace {

using namespace layoutcodec_internal;

bool decodeLine(ByteReader *in, LayoutLine *l, std::size_t *runBudget, std::size_t *glyphBudget)
{
    l->blockId = in->ulong();
    l->chapterIndex = in->ulong();
    l->startCodepoint = in->ulong();
    l->codepointCount = in->ulong();
    l->yOffsetPx = in->sint();
    l->heightPx = in->sint();
    l->baselinePx = in->sint();
    l->xOffsetPx = in->sint();
    l->widthPx = in->sint();
    l->fontPixelSize = in->sint();
    const unsigned char flags = in->byte();
    l->isImage = (flags & 1) != 0;
    l->isRule = (flags & 2) != 0;
    l->isDegradedNotice = (flags & 4) != 0;
    l->hasBullet = (flags & 8) != 0;
    l->resourceId = in->ulong();
    l->imageWidthPx = in->sint();
    l->imageHeightPx = in->sint();
    l->bulletIndentPx = in->sint();
    const std::size_t runCount = in->count(kMinRunBytes, *runBudget);
    if (!in->ok()) {
        return false;
    }
    *runBudget -= runCount;
    l->runs.resize(runCount);
    for (std::size_t r = 0; r < runCount; ++r) {
        LayoutRun &run = l->runs[r];
        run.xPx = in->sint();
        run.widthPx = in->sint();
        run.fontIndex = in->sint();
        run.pixelSize = in->sint();
        const unsigned char rf = in->byte();
        run.bold = (rf & 1) != 0;
        run.italic = (rf & 2) != 0;
        run.underline = (rf & 4) != 0;
        run.strike = (rf & 8) != 0;
        run.isLink = (rf & 16) != 0;
        const std::size_t glyphCount = in->count(kMinGlyphBytes, *glyphBudget);
        if (!in->ok()) {
            return false;
        }
        *glyphBudget -= glyphCount;
        run.glyphs.resize(glyphCount);
        long long prevCluster = 0;
        for (std::size_t g = 0; g < glyphCount; ++g) {
            ShapedGlyph &glyph = run.glyphs[g];
            glyph.glyphId = in->ulong();
            prevCluster += in->sint();
            if (prevCluster < 0 || prevCluster > 0x7FFFFFFFLL) {
                return false;
            }
            glyph.cluster = static_cast<std::size_t>(prevCluster);
            glyph.xAdvance = static_cast<long>(in->sint());
            glyph.yAdvance = static_cast<long>(in->sint());
            glyph.xOffset = static_cast<long>(in->sint());
            glyph.yOffset = static_cast<long>(in->sint());
        }
    }
    return in->ok();
}

} // namespace

LayoutDecodeStatus decodeLayoutWindow(const unsigned char *data, std::size_t size,
                                      const LayoutCacheKey &expected,
                                      std::vector<LayoutBlock> *blocks)
{
    if (!data || size < kLayoutCacheHeaderBytes || size > kMaxLayoutCacheFileBytes) {
        return kLayoutDecodeCorrupt;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        if (data[i] != static_cast<unsigned char>(kMagic[i])) {
            return kLayoutDecodeCorrupt;
        }
    }
    if (bbifReadU32(data + 4) != kLayoutCacheFormatVersion) {
        return kLayoutDecodeWrongVersion;
    }
    const unsigned long payloadBytes = bbifReadU32(data + 8);
    if (payloadBytes != size - kLayoutCacheHeaderBytes) {
        return kLayoutDecodeCorrupt;
    }
    const unsigned char *payload = data + kLayoutCacheHeaderBytes;
    if (bbifCrc32(payload, payloadBytes) != bbifReadU32(data + 12)) {
        return kLayoutDecodeCorrupt;
    }

    ByteReader in(payload, payloadBytes);
    LayoutCacheKey stored;
    stored.generation = in.str();
    stored.chunkId = in.ulong();
    stored.configKey = in.str();
    if (!in.ok()) {
        return kLayoutDecodeCorrupt;
    }
    if (!(stored == expected)) {
        return kLayoutDecodeKeyMismatch;
    }

    const std::size_t blockCount = in.count(kMinBlockBytes, kMaxLayoutCacheBlocks);
    std::size_t lineBudget = kMaxLines;
    std::size_t runBudget = kMaxRuns;
    std::size_t glyphBudget = kMaxGlyphs;
    std::vector<LayoutBlock> decoded(blockCount);
    for (std::size_t b = 0; b < blockCount && in.ok(); ++b) {
        LayoutBlock &blk = decoded[b];
        blk.blockId = in.ulong();
        blk.chapterIndex = in.ulong();
        blk.chunkId = in.ulong();
        blk.cumCodepoints = in.ulong();
        blk.totalCodepoints = in.ulong();
        const unsigned long type = in.ulong();
        if (!isValidBbifBlockType(static_cast<unsigned int>(type))) {
            return kLayoutDecodeCorrupt;
        }
        blk.type = static_cast<BbifBlockType>(type);
        blk.flags = static_cast<unsigned int>(in.ulong());
        blk.marginTopPx = in.sint();
        blk.marginBottomPx = in.sint();
        blk.totalHeightPx = in.sint();
        const std::size_t lineCount = in.count(kMinLineBytes, lineBudget);
        if (!in.ok()) {
            return kLayoutDecodeCorrupt;
        }
        lineBudget -= lineCount;
        blk.lines.resize(lineCount);
        for (std::size_t l = 0; l < lineCount; ++l) {
            if (!decodeLine(&in, &blk.lines[l], &runBudget, &glyphBudget)) {
                return kLayoutDecodeCorrupt;
            }
        }
    }
    if (!in.ok() || in.remaining() != 0) {
        return kLayoutDecodeCorrupt;
    }
    blocks->swap(decoded);
    return kLayoutDecodeOk;
}

} // namespace core
} // namespace berryreader

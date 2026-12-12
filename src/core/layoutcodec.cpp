#include "layoutcodec.h"

#include <sstream>

#include "bbifformat.h"
#include "layoutcodecinternal.h"

namespace berryreader {
namespace core {

namespace {

using namespace layoutcodec_internal;

void putVar(std::vector<unsigned char> *out, unsigned long long value)
{
    while (value >= 0x80ULL) {
        out->push_back(static_cast<unsigned char>((value & 0x7FULL) | 0x80ULL));
        value >>= 7;
    }
    out->push_back(static_cast<unsigned char>(value));
}

void putSigned(std::vector<unsigned char> *out, long long value)
{
    const unsigned long long u = static_cast<unsigned long long>(value);
    putVar(out, (u << 1) ^ (value < 0 ? ~0ULL : 0ULL));
}

void putString(std::vector<unsigned char> *out, const std::string &text)
{
    putVar(out, text.size());
    out->insert(out->end(), text.begin(), text.end());
}

unsigned char lineFlags(const LayoutLine &l)
{
    return static_cast<unsigned char>((l.isImage ? 1 : 0) | (l.isRule ? 2 : 0) |
                                      (l.isDegradedNotice ? 4 : 0) | (l.hasBullet ? 8 : 0));
}

unsigned char runFlags(const LayoutRun &r)
{
    return static_cast<unsigned char>((r.bold ? 1 : 0) | (r.italic ? 2 : 0) | (r.underline ? 4 : 0) |
                                      (r.strike ? 8 : 0) | (r.isLink ? 16 : 0));
}

void encodeLine(std::vector<unsigned char> *out, const LayoutLine &l)
{
    putVar(out, l.blockId);
    putVar(out, l.chapterIndex);
    putVar(out, l.startCodepoint);
    putVar(out, l.codepointCount);
    putSigned(out, l.yOffsetPx);
    putSigned(out, l.heightPx);
    putSigned(out, l.baselinePx);
    putSigned(out, l.xOffsetPx);
    putSigned(out, l.widthPx);
    putSigned(out, l.fontPixelSize);
    out->push_back(lineFlags(l));
    putVar(out, l.resourceId);
    putSigned(out, l.imageWidthPx);
    putSigned(out, l.imageHeightPx);
    putSigned(out, l.bulletIndentPx);
    putVar(out, l.runs.size());
    for (std::size_t r = 0; r < l.runs.size(); ++r) {
        const LayoutRun &run = l.runs[r];
        putSigned(out, run.xPx);
        putSigned(out, run.widthPx);
        putSigned(out, run.fontIndex);
        putSigned(out, run.pixelSize);
        out->push_back(runFlags(run));
        putVar(out, run.glyphs.size());
        long long prevCluster = 0;
        for (std::size_t g = 0; g < run.glyphs.size(); ++g) {
            const ShapedGlyph &glyph = run.glyphs[g];
            putVar(out, glyph.glyphId);
            const long long cluster = static_cast<long long>(glyph.cluster);
            putSigned(out, cluster - prevCluster);
            prevCluster = cluster;
            putSigned(out, glyph.xAdvance);
            putSigned(out, glyph.yAdvance);
            putSigned(out, glyph.xOffset);
            putSigned(out, glyph.yOffset);
        }
    }
}

} // namespace

bool LayoutCacheKey::operator==(const LayoutCacheKey &other) const
{
    return generation == other.generation && chunkId == other.chunkId &&
           configKey == other.configKey;
}

std::string layoutCacheFileName(const LayoutCacheKey &key)
{
    if (!isNamePart(key.generation) || !isNamePart(key.configKey)) {
        return std::string();
    }
    std::ostringstream name;
    name << key.generation << '_' << key.chunkId << '_' << key.configKey << ".blc";
    return name.str();
}

bool encodeLayoutWindow(const LayoutCacheKey &key, const std::vector<LayoutBlock> &blocks,
                        std::vector<unsigned char> *out)
{
    if (blocks.size() > kMaxLayoutCacheBlocks || !isNamePart(key.generation) ||
        !isNamePart(key.configKey)) {
        return false;
    }
    std::size_t lines = 0;
    std::size_t runs = 0;
    std::size_t glyphs = 0;
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        lines += blocks[b].lines.size();
        for (std::size_t l = 0; l < blocks[b].lines.size(); ++l) {
            runs += blocks[b].lines[l].runs.size();
            for (std::size_t r = 0; r < blocks[b].lines[l].runs.size(); ++r) {
                glyphs += blocks[b].lines[l].runs[r].glyphs.size();
            }
        }
    }
    if (lines > kMaxLines || runs > kMaxRuns || glyphs > kMaxGlyphs) {
        return false;
    }

    std::vector<unsigned char> payload;
    putString(&payload, key.generation);
    putVar(&payload, key.chunkId);
    putString(&payload, key.configKey);
    putVar(&payload, blocks.size());
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const LayoutBlock &blk = blocks[b];
        putVar(&payload, blk.blockId);
        putVar(&payload, blk.chapterIndex);
        putVar(&payload, blk.chunkId);
        putVar(&payload, blk.cumCodepoints);
        putVar(&payload, blk.totalCodepoints);
        putVar(&payload, static_cast<unsigned long long>(blk.type));
        putVar(&payload, blk.flags);
        putSigned(&payload, blk.marginTopPx);
        putSigned(&payload, blk.marginBottomPx);
        putSigned(&payload, blk.totalHeightPx);
        putVar(&payload, blk.lines.size());
        for (std::size_t l = 0; l < blk.lines.size(); ++l) {
            encodeLine(&payload, blk.lines[l]);
        }
    }
    if (payload.size() + kLayoutCacheHeaderBytes > kMaxLayoutCacheFileBytes) {
        return false;
    }

    out->assign(kLayoutCacheHeaderBytes, 0);
    for (std::size_t i = 0; i < 4; ++i) {
        (*out)[i] = static_cast<unsigned char>(kMagic[i]);
    }
    bbifWriteU32(&(*out)[4], kLayoutCacheFormatVersion);
    bbifWriteU32(&(*out)[8], static_cast<unsigned long>(payload.size()));
    bbifWriteU32(&(*out)[12], bbifCrc32(&payload[0], payload.size()));
    out->insert(out->end(), payload.begin(), payload.end());
    return true;
}

unsigned long long estimateLayoutBytes(const std::vector<LayoutBlock> &blocks)
{
    unsigned long long total = static_cast<unsigned long long>(blocks.size()) * sizeof(LayoutBlock);
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const std::vector<LayoutLine> &lines = blocks[b].lines;
        total += static_cast<unsigned long long>(lines.size()) * sizeof(LayoutLine);
        for (std::size_t l = 0; l < lines.size(); ++l) {
            const std::vector<LayoutRun> &runs = lines[l].runs;
            total += static_cast<unsigned long long>(runs.size()) * sizeof(LayoutRun);
            for (std::size_t r = 0; r < runs.size(); ++r) {
                total += static_cast<unsigned long long>(runs[r].glyphs.size()) * sizeof(ShapedGlyph);
            }
        }
    }
    return total;
}

} // namespace core
} // namespace berryreader

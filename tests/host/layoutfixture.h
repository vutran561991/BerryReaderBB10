#ifndef BERRYREADER_TESTS_LAYOUTFIXTURE_H
#define BERRYREADER_TESTS_LAYOUTFIXTURE_H

#include <vector>

#include "core/layoutcodec.h"

namespace layoutfixture {

using namespace berryreader::core;

inline LayoutCacheKey testKey()
{
    return LayoutCacheKey("g20261201", 12, "lk1-0123456789abcdef");
}

inline std::vector<LayoutBlock> sampleWindow()
{
    std::vector<LayoutBlock> blocks;
    for (unsigned long b = 0; b < 3; ++b) {
        LayoutBlock blk;
        blk.blockId = 100 + b;
        blk.chapterIndex = 4;
        blk.chunkId = 12;
        blk.cumCodepoints = 1000 * b;
        blk.totalCodepoints = 900;
        blk.type = b == 1 ? kBbifBlockHeading2 : kBbifBlockParagraph;
        blk.flags = b == 2 ? kBlockContinuation : 0;
        blk.marginTopPx = -3;
        blk.marginBottomPx = 12;
        blk.totalHeightPx = 80;
        for (unsigned long l = 0; l < 2; ++l) {
            LayoutLine line;
            line.blockId = blk.blockId;
            line.chapterIndex = 4;
            line.startCodepoint = 45 * l;
            line.codepointCount = 45;
            line.yOffsetPx = static_cast<int>(40 * l);
            line.heightPx = 40;
            line.baselinePx = 30;
            line.xOffsetPx = -2;
            line.widthPx = 500;
            line.fontPixelSize = 20;
            line.hasBullet = (b == 0 && l == 0);
            line.bulletIndentPx = line.hasBullet ? 24 : 0;
            LayoutRun run;
            run.xPx = 4;
            run.widthPx = 300;
            run.fontIndex = 1;
            run.pixelSize = 20;
            run.bold = true;
            run.italic = (l == 1);
            run.underline = true;
            run.strike = false;
            run.isLink = (l == 1);
            for (std::size_t g = 0; g < 5; ++g) {
                ShapedGlyph glyph;
                glyph.glyphId = 3000UL + static_cast<unsigned long>(g) * 7UL;
                glyph.cluster = g == 3 ? 2 : g * 2;  // a cluster that goes backwards (RTL run)
                glyph.xAdvance = 640 + static_cast<long>(g);
                glyph.yAdvance = 0;
                glyph.xOffset = g == 1 ? -64 : 0;
                glyph.yOffset = g == 2 ? 128 : 0;
                run.glyphs.push_back(glyph);
            }
            line.runs.push_back(run);
            blk.lines.push_back(line);
        }
        blocks.push_back(blk);
    }
    LayoutBlock image;
    image.blockId = 103;
    image.type = kBbifBlockImage;
    LayoutLine il;
    il.isImage = true;
    il.resourceId = 9;
    il.imageWidthPx = 320;
    il.imageHeightPx = 200;
    il.heightPx = 200;
    image.lines.push_back(il);
    LayoutBlock rule;
    rule.blockId = 104;
    rule.type = kBbifBlockHorizontalRule;
    LayoutLine rl;
    rl.isRule = true;
    rl.isDegradedNotice = true;
    rule.lines.push_back(rl);
    blocks.push_back(image);
    blocks.push_back(rule);
    return blocks;
}

} // namespace layoutfixture

#endif

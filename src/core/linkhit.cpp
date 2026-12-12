#include "linkhit.h"

namespace berryreader {
namespace core {

namespace {

const BbifBlockData *findRawBlock(const std::vector<BbifBlockData> &blocks, unsigned long blockId)
{
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].blockId == blockId) {
            return &blocks[i];
        }
    }
    return 0;
}

/** The link of `block` that covers the byte `at`, or 0. */
const BbifInlineRun *findLinkRun(const BbifBlockData &block, std::size_t at)
{
    for (std::size_t i = 0; i < block.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = block.inlineRuns[i];
        if ((r.flags & kInlineLink) != 0 && r.targetChapterIndex != kBbifNoChapter &&
            at >= r.byteOffset && at - r.byteOffset < r.byteLength) {
            return &r;
        }
    }
    return 0;
}

/** Distance from `v` to the span [from, from + length), 0 inside it. */
int distanceTo(int v, int from, int length)
{
    if (v < from) {
        return from - v;
    }
    return v < from + length ? 0 : v - (from + length) + 1;
}

} // namespace

void collectLinkBoxes(const std::vector<LayoutBlock> &blocks,
                      const std::vector<BbifBlockData> &rawBlocks,
                      const std::vector<PageLineSlice> &lines, int marginPx,
                      std::vector<LinkBox> *out)
{
    if (out == 0) {
        return;
    }
    out->clear();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].blockIdx >= blocks.size() ||
            lines[i].lineIdx >= blocks[lines[i].blockIdx].lines.size()) {
            continue;
        }
        const LayoutBlock &blk = blocks[lines[i].blockIdx];
        const LayoutLine &line = blk.lines[lines[i].lineIdx];
        const BbifBlockData *raw = 0;
        for (std::size_t r = 0; r < line.runs.size(); ++r) {
            const LayoutRun &run = line.runs[r];
            if (!run.isLink || run.glyphs.empty() || run.widthPx <= 0) {
                continue;
            }
            if (raw == 0) {
                raw = findRawBlock(rawBlocks, blk.blockId);
                if (raw == 0) {
                    break;
                }
            }
            // A layout run never spans two inline runs: any of its glyphs names the link.
            const BbifInlineRun *link = findLinkRun(*raw, run.glyphs[0].cluster);
            if (link == 0) {
                continue;
            }
            if (out->size() >= kMaxLinkBoxes) {
                return;
            }
            LinkBox box;
            box.x = marginPx + line.xOffsetPx + run.xPx;
            box.y = lines[i].drawY;
            box.width = run.widthPx;
            box.height = line.heightPx;
            box.chapterIndex = link->targetChapterIndex;
            box.blockId = link->targetBlockId;
            box.codepointOffset = link->targetCodepointOffset;
            out->push_back(box);
        }
    }
}

int findLinkBox(const std::vector<LinkBox> &boxes, int x, int y, int slopPx)
{
    int best = -1;
    long bestDistance = 0;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const int dx = distanceTo(x, boxes[i].x, boxes[i].width);
        const int dy = distanceTo(y, boxes[i].y, boxes[i].height);
        if (dx > slopPx || dy > slopPx) {
            continue;
        }
        const long distance = static_cast<long>(dx) * dx + static_cast<long>(dy) * dy;
        if (best < 0 || distance < bestDistance) {
            best = static_cast<int>(i);
            bestDistance = distance;
        }
    }
    return best;
}

} // namespace core
} // namespace berryreader

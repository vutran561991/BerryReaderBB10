#include "paginator.h"

namespace berryreader {
namespace core {

namespace {

int maxGap(int a, int b)
{
    return a > b ? a : b;
}

void updatePageEnd(const LayoutBlock &blk, const LayoutLine &line, PageSlice *page)
{
    if (page->lines.empty()) {
        page->startBlockId = blk.blockId;
        page->startCodepoint = line.startCodepoint;
    }
    page->endBlockId = blk.blockId;
    page->endCodepoint = line.startCodepoint + line.codepointCount;
}

} // namespace

PageSlice::PageSlice()
    : startBlockId(0)
    , startCodepoint(0)
    , endBlockId(0)
    , endCodepoint(0)
{
}

bool Paginator::buildPages(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                           std::vector<PageSlice> *pages) const
{
    if (pages == 0) {
        return false;
    }
    pages->clear();
    const int contentH = config.contentHeight();
    const int topBase = config.marginPx;
    PageSlice current;
    int y = 0;
    bool hasPrevBlock = false;
    int prevBottomMargin = 0;

    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const LayoutBlock &blk = blocks[b];
        if (blk.lines.empty()) {
            continue;
        }
        int gap = hasPrevBlock ? maxGap(prevBottomMargin, blk.marginTopPx) : 0;
        for (std::size_t l = 0; l < blk.lines.size(); ++l) {
            const LayoutLine &line = blk.lines[l];
            const int needY = (l == 0 && !current.lines.empty()) ? (y + gap) : y;
            if (!current.lines.empty() && needY + line.heightPx > contentH) {
                pages->push_back(current);
                current = PageSlice();
                y = 0;
                gap = 0;
            }
            const int placeY = (l == 0 && !current.lines.empty()) ? (y + gap) : y;
            updatePageEnd(blk, line, &current);
            current.lines.push_back(PageLineSlice(b, l, topBase + placeY));
            y = placeY + line.heightPx;
        }
        hasPrevBlock = true;
        prevBottomMargin = blk.marginBottomPx;
    }
    if (!current.lines.empty()) {
        pages->push_back(current);
    }
    return true;
}

int Paginator::findPageForLocation(const std::vector<PageSlice> &pages,
                                   const std::vector<LayoutBlock> &blocks,
                                   unsigned long blockId, unsigned long codepointOffset) const
{
    (void)blocks;
    if (pages.empty()) {
        return 0;
    }
    for (std::size_t p = 0; p < pages.size(); ++p) {
        const PageSlice &pg = pages[p];
        if (blockId < pg.startBlockId) {
            return static_cast<int>(p);
        }
        if (blockId > pg.endBlockId) {
            continue;
        }
        const bool afterStart = (blockId > pg.startBlockId) || (codepointOffset >= pg.startCodepoint);
        const bool beforeEnd = (blockId < pg.endBlockId) || (codepointOffset < pg.endCodepoint) ||
                               (pg.endCodepoint == 0 && codepointOffset == 0);
        if (afterStart && beforeEnd) {
            return static_cast<int>(p);
        }
    }
    return static_cast<int>(pages.size() - 1);
}

bool Paginator::buildSinglePageFrom(const std::vector<LayoutBlock> &blocks,
                                    const LayoutConfig &config, unsigned long blockId,
                                    unsigned long codepointOffset, PageSlice *outPage) const
{
    if (outPage == 0) {
        return false;
    }
    *outPage = PageSlice();
    if (blocks.empty()) {
        return true;
    }
    std::size_t startB = 0;
    std::size_t startL = 0;
    Paginator::locateBlockAndLine(blocks, blockId, codepointOffset, &startB, &startL);

    const int contentH = config.contentHeight();
    const int topBase = config.marginPx;
    int y = 0;
    bool hasPrev = false;
    int prevBottom = 0;

    for (std::size_t b = startB; b < blocks.size(); ++b) {
        const LayoutBlock &blk = blocks[b];
        if (blk.lines.empty()) {
            continue;
        }
        const int gap = hasPrev ? maxGap(prevBottom, blk.marginTopPx) : 0;
        const std::size_t firstL = (b == startB) ? startL : 0;
        for (std::size_t l = firstL; l < blk.lines.size(); ++l) {
            const LayoutLine &line = blk.lines[l];
            const int placeY = (l == firstL && !outPage->lines.empty()) ? (y + gap) : y;
            if (!outPage->lines.empty() && placeY + line.heightPx > contentH) {
                return true;
            }
            updatePageEnd(blk, line, outPage);
            outPage->lines.push_back(PageLineSlice(b, l, topBase + placeY));
            y = placeY + line.heightPx;
        }
        hasPrev = true;
        prevBottom = blk.marginBottomPx;
    }
    return true;
}

int Paginator::chapterProgressPermille(const std::vector<LayoutBlock> &blocks,
                                       const PageSlice &page,
                                       unsigned long chapterTotalCodepoints, bool atEnd)
{
    if (atEnd) {
        return 1000;
    }
    if (chapterTotalCodepoints == 0 || page.lines.empty()) {
        return 0;
    }
    const std::size_t bIdx = page.lines[0].blockIdx;
    if (bIdx >= blocks.size()) {
        return 0;
    }
    const unsigned long long absCp =
        static_cast<unsigned long long>(blocks[bIdx].cumCodepoints) +
        static_cast<unsigned long long>(page.startCodepoint);
    if (absCp >= static_cast<unsigned long long>(chapterTotalCodepoints)) {
        return 1000;
    }
    return static_cast<int>((absCp * 1000ULL) /
                            static_cast<unsigned long long>(chapterTotalCodepoints));
}

void Paginator::locateBlockAndLine(const std::vector<LayoutBlock> &blocks, unsigned long blockId,
                                   unsigned long codepointOffset, std::size_t *outBlockIdx,
                                   std::size_t *outLineIdx)
{
    *outBlockIdx = 0;
    *outLineIdx = 0;
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        if (blocks[b].blockId == blockId) {
            *outBlockIdx = b;
            const std::vector<LayoutLine> &lines = blocks[b].lines;
            for (std::size_t l = 0; l < lines.size(); ++l) {
                const unsigned long lineEnd = lines[l].startCodepoint + lines[l].codepointCount;
                if (codepointOffset < lineEnd || l + 1 == lines.size()) {
                    *outLineIdx = l;
                    return;
                }
            }
            return;
        }
        if (blocks[b].blockId > blockId) {
            *outBlockIdx = b;
            *outLineIdx = 0;
            return;
        }
    }
    if (!blocks.empty()) {
        *outBlockIdx = blocks.size() - 1;
        if (!blocks[*outBlockIdx].lines.empty()) {
            *outLineIdx = blocks[*outBlockIdx].lines.size() - 1;
        }
    }
}

} // namespace core
} // namespace berryreader

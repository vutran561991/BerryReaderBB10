#include "doctest.h"

#include <string>
#include <vector>

#include "core/paginator.h"

using namespace berryreader::core;

namespace {

LayoutBlock makeFakeBlock(unsigned long blockId, unsigned long cumCp, int linesCount,
                          int lineHeightPx, int cpPerLine)
{
    LayoutBlock blk;
    blk.blockId = blockId;
    blk.chapterIndex = 0;
    blk.cumCodepoints = cumCp;
    blk.totalCodepoints = static_cast<unsigned long>(linesCount * cpPerLine);
    blk.marginTopPx = 10;
    blk.marginBottomPx = 10;
    for (int i = 0; i < linesCount; ++i) {
        LayoutLine line;
        line.blockId = blockId;
        line.startCodepoint = static_cast<unsigned long>(i * cpPerLine);
        line.codepointCount = static_cast<unsigned long>(cpPerLine);
        line.yOffsetPx = i * lineHeightPx;
        line.heightPx = lineHeightPx;
        line.baselinePx = lineHeightPx - 4;
        blk.lines.push_back(line);
    }
    blk.totalHeightPx = linesCount * lineHeightPx;
    return blk;
}

} // namespace

TEST_CASE("Paginator builds pages, locates targets, jumps directly, and computes honest permille")
{
    std::vector<LayoutBlock> blocks;
    blocks.push_back(makeFakeBlock(10, 0, 4, 30, 25));     // 120px, cp 0..99
    blocks.push_back(makeFakeBlock(11, 100, 5, 30, 20));   // 150px, cp 100..199
    blocks.push_back(makeFakeBlock(12, 200, 4, 30, 25));   // 120px, cp 200..299

    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    // contentHeight = 160 - 40 = 120px -> 4 lines per page cleanly.
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 160);

    Paginator paginator;
    std::vector<PageSlice> pages;
    REQUIRE(paginator.buildPages(blocks, cfg, &pages));
    REQUIRE(pages.size() >= 3);
    CHECK(pages[0].startBlockId == 10);
    CHECK(pages[0].startCodepoint == 0);

    // Locate block 11, codepoint 45 -> line 2 inside block 11.
    const int found = paginator.findPageForLocation(pages, blocks, 11, 45);
    CHECK(found > 0);
    CHECK(found < static_cast<int>(pages.size()));

    // Direct single-page slice from (11, 45) without paginating block 10.
    PageSlice direct;
    REQUIRE(paginator.buildSinglePageFrom(blocks, cfg, 11, 45, &direct));
    CHECK(direct.startBlockId == 11);
    CHECK(direct.startCodepoint == 40);
    CHECK(!direct.lines.empty());

    // Chapter progress permille: block 11 offset 40 -> absCp 140 out of 300 -> 466 permille.
    CHECK(Paginator::chapterProgressPermille(blocks, direct, 300, false) == 466);
    CHECK(Paginator::chapterProgressPermille(blocks, direct, 300, true) == 1000);
}

TEST_CASE("ScrollWindow compensates scrollY on prepend and bounded top eviction")
{
    ScrollWindow win;
    win.reset(200, 20);

    std::vector<LayoutBlock> initial;
    for (unsigned long i = 0; i < 6; ++i) {
        initial.push_back(makeFakeBlock(100 + i, i * 50, 3, 30, 10)); // 90px + 10px gap
    }
    win.setBlocks(initial);
    REQUIRE(win.blockCount() == 6);
    CHECK(win.totalHeightPx() > 200);

    // Jump to block 103 -> non-zero scrollY.
    REQUIRE(win.jumpTo(103, 0));
    const int beforePrependY = win.scrollY();
    CHECK(beforePrependY > 0);

    // Prepending a block above the viewport must shift scrollY by the exact prepended delta.
    win.prependBlock(makeFakeBlock(99, 0, 3, 30, 10));
    CHECK(win.scrollY() == beforePrependY + 100);

    // Verify top visible location still points at block 103.
    unsigned long locBlk = 0;
    unsigned long locCp = 0;
    unsigned long locCum = 0;
    REQUIRE(win.currentLocation(&locBlk, &locCp, &locCum));
    CHECK(locBlk == 103);

    // Append blocks past kMaxScrollWindowBlocks to verify bounded eviction & scrollY compensation.
    for (unsigned long i = 0; i < kMaxScrollWindowBlocks; ++i) {
        win.appendBlock(makeFakeBlock(200 + i, 500 + i * 30, 3, 30, 10));
    }
    CHECK(win.blockCount() == static_cast<int>(kMaxScrollWindowBlocks));

    // Edge reporting on scrollBy.
    std::string edge;
    win.jumpTo(win.blockAt(0)->blockId, 0);
    win.scrollBy(-5000, &edge);
    CHECK(win.scrollY() == 0);
    win.scrollBy(-10, &edge);
    CHECK(edge == "start");

    win.scrollBy(100000, &edge);
    CHECK(win.scrollY() == win.maxScrollY());
    win.scrollBy(10, &edge);
    CHECK(edge == "end");

    std::vector<PageLineSlice> visible;
    win.visibleLines(&visible);
    CHECK(!visible.empty());
}

TEST_CASE("ScrollWindow slides cleanly across chapters > 48 blocks in both directions")
{
    const std::size_t kTotalBlocks = 80;
    std::vector<LayoutBlock> all;
    for (unsigned long i = 0; i < kTotalBlocks; ++i) {
        all.push_back(makeFakeBlock(i, i * 30, 3, 30, 10)); // 90px height + 10px gap = 100px
    }

    ScrollWindow win;
    win.reset(250, 20);
    std::size_t winStart = 0;
    std::size_t winEnd = kMaxScrollWindowBlocks;
    std::vector<LayoutBlock> slice(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(winEnd));
    win.setBlocks(slice);
    REQUIRE(win.blockCount() == static_cast<int>(kMaxScrollWindowBlocks));

    // Slide forward across all blocks > 48 using appendBlock + scrollBy.
    std::string edge;
    const int step = 200;
    while (true) {
        while (winEnd < all.size() && win.scrollY() + step > win.maxScrollY()) {
            const int prevScroll = win.scrollY();
            unsigned long prevLocBlk = 0;
            REQUIRE(win.currentLocation(&prevLocBlk, 0, 0));
            win.appendBlock(all[winEnd]);
            ++winEnd;
            winStart = winEnd - static_cast<std::size_t>(win.blockCount());
            // scrollY compensated by evicted top block height (100px) so visible block stays stable.
            CHECK(win.scrollY() == (prevScroll >= 100 ? prevScroll - 100 : 0));
            unsigned long afterLocBlk = 0;
            REQUIRE(win.currentLocation(&afterLocBlk, 0, 0));
            CHECK(afterLocBlk == prevLocBlk);
        }
        win.scrollBy(step, &edge);
        if (edge == "end") {
            break;
        }
    }
    CHECK(winEnd == kTotalBlocks);
    CHECK(winStart == kTotalBlocks - kMaxScrollWindowBlocks);
    CHECK(win.scrollY() == win.maxScrollY());
    unsigned long tailBlk = 0;
    REQUIRE(win.currentLocation(&tailBlk, 0, 0));
    CHECK(tailBlk >= 75);

    // Slide backward across the entire chapter back to block 0 using prependBlock + scrollBy.
    while (true) {
        while (winStart > 0 && win.scrollY() - step < 0) {
            const int prevScroll = win.scrollY();
            unsigned long prevLocBlk = 0;
            REQUIRE(win.currentLocation(&prevLocBlk, 0, 0));
            --winStart;
            win.prependBlock(all[winStart]);
            winEnd = winStart + static_cast<std::size_t>(win.blockCount());
            CHECK(win.scrollY() == prevScroll + 100);
            unsigned long afterLocBlk = 0;
            REQUIRE(win.currentLocation(&afterLocBlk, 0, 0));
            CHECK(afterLocBlk == prevLocBlk);
        }
        win.scrollBy(-step, &edge);
        if (edge == "start") {
            break;
        }
    }
    CHECK(winStart == 0);
    CHECK(win.scrollY() == 0);
    unsigned long headBlk = 999;
    REQUIRE(win.currentLocation(&headBlk, 0, 0));
    CHECK(headBlk == 0);

    // Verify chunk-edge positioning helpers (forward: jumpToViewportBottomAt, backward: jumpTo + negative delta).
    std::vector<LayoutBlock> centerSlice(all.begin() + 20, all.begin() + 68);
    win.setBlocks(centerSlice);
    REQUIRE(win.jumpToViewportBottomAt(45));
    const int beforeFwdScroll = win.scrollY();
    win.scrollBy(150, &edge);
    CHECK(edge == "none");
    CHECK(win.scrollY() == beforeFwdScroll + 150);

    REQUIRE(win.jumpTo(45, 0));
    const int atBlock45Top = win.scrollY();
    CHECK(atBlock45Top > 200);
    win.scrollBy(-180, &edge);
    CHECK(edge == "none");
    CHECK(win.scrollY() == atBlock45Top - 180);
    unsigned long backBlk = 0;
    REQUIRE(win.currentLocation(&backBlk, 0, 0));
    CHECK(backBlk < 45);
    CHECK(backBlk >= 42);
}

namespace {

/** Line counts 1, 3, 1, 2 repeating: no two neighbours alike, so a wrong list shows at once. */
int linesForBlock(unsigned long id)
{
    static const int counts[4] = {1, 3, 1, 2};
    return counts[id % 4];
}

std::vector<LayoutBlock> makeChapter(std::size_t total)
{
    std::vector<LayoutBlock> all;
    unsigned long cum = 0;
    for (unsigned long i = 0; i < total; ++i) {
        all.push_back(makeFakeBlock(i, cum, linesForBlock(i), 30, 10));
        cum += static_cast<unsigned long>(linesForBlock(i) * 10);
    }
    return all;
}

/**
 * Checks that every slice of `win.visibleLines` names a real line of `win.blocks()`, that no line
 * repeats, that the lines intersect the viewport, and that every block between the first and the
 * last visible one has all of its lines drawn. Returns the number of slices.
 */
std::size_t checkWindowSlices(const ScrollWindow &win, int viewportHeight,
                              unsigned long firstId, unsigned long lastId)
{
    std::vector<PageLineSlice> visible;
    win.visibleLines(&visible);
    CHECK(!visible.empty());
    std::vector<std::size_t> perBlock(win.blocks().size(), 0);
    std::size_t prevB = 0;
    std::size_t prevL = 0;
    for (std::size_t i = 0; i < visible.size(); ++i) {
        const PageLineSlice &s = visible[i];
        REQUIRE(s.blockIdx < win.blocks().size());
        const LayoutBlock &blk = win.blocks()[s.blockIdx];
        REQUIRE(s.lineIdx < blk.lines.size());
        CHECK(blk.blockId >= firstId);
        CHECK(blk.blockId <= lastId);
        CHECK(blk.lines[s.lineIdx].blockId == blk.blockId);
        CHECK(s.drawY + blk.lines[s.lineIdx].heightPx > 0);
        CHECK(s.drawY < viewportHeight);
        if (i > 0) {  // strictly increasing (block, line): each line exactly once
            CHECK((s.blockIdx > prevB || (s.blockIdx == prevB && s.lineIdx > prevL)));
        }
        prevB = s.blockIdx;
        prevL = s.lineIdx;
        ++perBlock[s.blockIdx];
    }
    const std::size_t firstB = visible.front().blockIdx;
    const std::size_t lastB = visible.back().blockIdx;
    for (std::size_t b = firstB + 1; b < lastB; ++b) {
        CHECK(perBlock[b] == win.blocks()[b].lines.size());
    }
    return visible.size();
}

} // namespace

TEST_CASE("ScrollWindow slices index the window's own list, also when it starts at block k > 0")
{
    const std::vector<LayoutBlock> all = makeChapter(120);
    const int vh = 260;

    ScrollWindow win;
    win.reset(vh, 20);
    const std::size_t k = 30;
    win.setBlocks(std::vector<LayoutBlock>(all.begin() + static_cast<std::ptrdiff_t>(k),
                                           all.begin() + static_cast<std::ptrdiff_t>(k + kMaxScrollWindowBlocks)));
    REQUIRE(win.blockCount() == static_cast<int>(kMaxScrollWindowBlocks));
    REQUIRE(win.blocks().size() == kMaxScrollWindowBlocks);
    CHECK(win.blocks()[0].blockId == k);

    // Top of the window, then a few scroll positions inside it.
    std::string edge;
    for (int step = 0; step < 6; ++step) {
        const std::size_t n = checkWindowSlices(win, vh, k, k + kMaxScrollWindowBlocks - 1);
        CHECK(n >= 3);
        win.scrollBy(170, &edge);
    }

    // The old lookup (a slice index into the whole chapter list) names other blocks: the bug.
    // Resolved against the window list every slice names a block of the window; resolved
    // against the chapter list (window start k > 0) it never names the same block.
    std::vector<PageLineSlice> visible;
    win.visibleLines(&visible);
    REQUIRE(!visible.empty());
    for (std::size_t i = 0; i < visible.size(); ++i) {
        const std::size_t b = visible[i].blockIdx;
        CHECK(win.blocks()[b].blockId == win.blockAt(b)->blockId);
        CHECK(win.blocks()[b].blockId != all[b].blockId);
    }

    // appendBlock evicts at the top: the start moves on, the slices still follow the window list.
    for (std::size_t i = 0; i < 20; ++i) {
        win.appendBlock(all[k + kMaxScrollWindowBlocks + i]);
    }
    CHECK(win.blocks()[0].blockId == k + 20);
    win.jumpTo(k + 40, 0);
    checkWindowSlices(win, vh, k + 20, k + 20 + kMaxScrollWindowBlocks - 1);
    win.scrollBy(300, &edge);
    checkWindowSlices(win, vh, k + 20, k + 20 + kMaxScrollWindowBlocks - 1);

    // prependBlock adds at the top and keeps the same guarantee.
    for (std::size_t i = 0; i < 5; ++i) {
        win.prependBlock(all[k + 19 - i]);
    }
    CHECK(win.blocks()[0].blockId == k + 15);
    checkWindowSlices(win, vh, k + 15, k + 15 + kMaxScrollWindowBlocks - 1);
}

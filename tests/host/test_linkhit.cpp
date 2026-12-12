// Following a link by tapping it: where the link runs of a drawn page are and which one a finger
// at (x, y) means.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/linkhit.h"

using namespace berryreader::core;

namespace {

LayoutRun linkRun(int x, int width, unsigned long cluster, bool isLink = true)
{
    LayoutRun run;
    run.xPx = x;
    run.widthPx = width;
    run.isLink = isLink;
    ShapedGlyph g;
    g.cluster = cluster;
    run.glyphs.push_back(g);
    return run;
}

BbifInlineRun inlineLink(unsigned long offset, unsigned long length, unsigned int chapter,
                         unsigned long block, unsigned long cp)
{
    BbifInlineRun r;
    r.byteOffset = offset;
    r.byteLength = length;
    r.flags = kInlineLink;
    r.targetChapterIndex = chapter;
    r.targetBlockId = block;
    r.targetCodepointOffset = cp;
    return r;
}

/** One block "see one and two": links on "one" (bytes 4..7) and "two" (bytes 12..15). */
struct Page {
    std::vector<LayoutBlock> blocks;
    std::vector<BbifBlockData> raw;
    std::vector<PageLineSlice> lines;

    Page()
    {
        LayoutBlock blk;
        blk.blockId = 7;
        LayoutLine line;
        line.blockId = 7;
        line.heightPx = 30;
        line.xOffsetPx = 5;
        line.runs.push_back(linkRun(0, 40, 0, false));
        line.runs.push_back(linkRun(40, 30, 4));
        line.runs.push_back(linkRun(200, 30, 12));
        blk.lines.push_back(line);
        blocks.push_back(blk);
        BbifBlockData data;
        data.blockId = 7;
        data.text = "see one and two";
        data.inlineRuns.push_back(inlineLink(4, 3, 2, 90, 11));
        data.inlineRuns.push_back(inlineLink(12, 3, 3, kBbifNoBlock, 0));
        raw.push_back(data);
        lines.push_back(PageLineSlice(0, 0, 100));
    }
};

} // namespace

TEST_CASE("link boxes are where the renderer draws the link text")
{
    const Page page;
    std::vector<LinkBox> boxes(3);
    collectLinkBoxes(page.blocks, page.raw, page.lines, 20, &boxes);
    REQUIRE(boxes.size() == 2);
    CHECK(boxes[0].x == 65);
    CHECK(boxes[0].y == 100);
    CHECK(boxes[0].width == 30);
    CHECK(boxes[0].height == 30);
    CHECK(boxes[0].chapterIndex == 2);
    CHECK(boxes[0].blockId == 90);
    CHECK(boxes[0].codepointOffset == 11);
    CHECK(boxes[1].chapterIndex == 3);
    CHECK(boxes[1].blockId == kBbifNoBlock);
}

TEST_CASE("a tap takes the nearest link within the finger slop")
{
    const Page page;
    std::vector<LinkBox> boxes;
    collectLinkBoxes(page.blocks, page.raw, page.lines, 20, &boxes);
    CHECK(findLinkBox(boxes, 70, 110, kLinkTouchSlopPx) == 0);
    CHECK(findLinkBox(boxes, 230, 129, kLinkTouchSlopPx) == 1);
    CHECK(findLinkBox(boxes, 65 - 24, 110, kLinkTouchSlopPx) == 0);
    CHECK(findLinkBox(boxes, 65 - 25, 110, kLinkTouchSlopPx) == -1);
    CHECK(findLinkBox(boxes, 70, 100 - 24, kLinkTouchSlopPx) == 0);
    CHECK(findLinkBox(boxes, 70, 129 + 25, kLinkTouchSlopPx) == -1);
    CHECK(findLinkBox(boxes, 160, 110, 100) == 1);  // 66 px from the first, 65 from the second
    CHECK(findLinkBox(boxes, 160 - 2, 110, 100) == 0);
    CHECK(findLinkBox(boxes, 200, 110, 200) == 1);
    CHECK(findLinkBox(std::vector<LinkBox>(), 70, 110, kLinkTouchSlopPx) == -1);
}

TEST_CASE("runs without a place in the book give no box")
{
    Page page;
    page.raw[0].inlineRuns[0].targetChapterIndex = kBbifNoChapter;
    page.raw[0].inlineRuns[1].flags = 0;
    std::vector<LinkBox> boxes;
    collectLinkBoxes(page.blocks, page.raw, page.lines, 0, &boxes);
    CHECK(boxes.empty());

    page = Page();
    page.raw[0].blockId = 8;  // the raw block of the line is gone
    collectLinkBoxes(page.blocks, page.raw, page.lines, 0, &boxes);
    CHECK(boxes.empty());

    page = Page();
    page.blocks[0].lines[0].runs[1].glyphs.clear();
    page.blocks[0].lines[0].runs[2].widthPx = 0;
    page.lines.push_back(PageLineSlice(0, 9, 0));  // stale slices are skipped
    page.lines.push_back(PageLineSlice(9, 0, 0));
    collectLinkBoxes(page.blocks, page.raw, page.lines, 0, &boxes);
    CHECK(boxes.empty());
    collectLinkBoxes(page.blocks, page.raw, page.lines, 0, 0);  // no output: no crash
}

TEST_CASE("the boxes of a frame are bounded")
{
    Page page;
    for (std::size_t i = 0; i < kMaxLinkBoxes; ++i) {
        page.lines.push_back(PageLineSlice(0, 0, static_cast<int>(i)));
    }
    std::vector<LinkBox> boxes;
    collectLinkBoxes(page.blocks, page.raw, page.lines, 0, &boxes);
    CHECK(boxes.size() == kMaxLinkBoxes);
}

TEST_CASE("link boxes resolve against the scroll window list, not the chapter list")
{
    // A chapter of three blocks (ids 5, 6, 7); the window starts at block 7, so its list holds
    // only that block and the slices of visibleLines index it as 0.
    const Page page;  // raw block 7 and its layout block
    std::vector<LayoutBlock> chapter;
    for (unsigned long id = 5; id < 7; ++id) {
        LayoutBlock filler;
        filler.blockId = id;
        LayoutLine fl;
        fl.blockId = id;
        fl.heightPx = 30;
        filler.lines.push_back(fl);
        chapter.push_back(filler);
    }
    chapter.push_back(page.blocks[0]);
    const std::vector<LayoutBlock> window(chapter.begin() + 2, chapter.end());
    REQUIRE(window.size() == 1);
    REQUIRE(window[0].blockId == 7);

    std::vector<LinkBox> boxes;
    collectLinkBoxes(window, page.raw, page.lines, 20, &boxes);
    REQUIRE(boxes.size() == 2);
    CHECK(boxes[0].x == 65);
    CHECK(boxes[0].y == 100);
    CHECK(boxes[0].blockId == 90);

    // Resolved against the whole chapter, slice 0 would name block 5 (no links): the old bug.
    collectLinkBoxes(chapter, page.raw, page.lines, 20, &boxes);
    CHECK(boxes.empty());

    // A window block without a raw block (stale) is skipped without a crash.
    std::vector<BbifBlockData> noRaw;
    collectLinkBoxes(window, noRaw, page.lines, 20, &boxes);
    CHECK(boxes.empty());
}

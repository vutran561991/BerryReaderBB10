// Regression tests for the native reader navigation fixes (review of b95c352, item 2): opening a
// chapter that starts with images, a chapter offset read as an in-block offset, a window read that
// scanned the chapter from its first block, and the page/scroll continuity across a window edge.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifreader.h"
#include "core/bbifwriter.h"
#include "core/paginator.h"
#include "core/windowtarget.h"

using namespace berryreader::core;

namespace {

/** Counts what the reader asks of the index file. */
class CountingSource : public BbifByteSource
{
public:
    explicit CountingSource(const std::vector<unsigned char> &bytes) : m_inner(bytes), calls(0), bytes(0) {}
    unsigned long long size() const { return m_inner.size(); }
    bool readAt(unsigned long long offset, std::size_t length, unsigned char *out)
    {
        ++calls;
        bytes += length;
        return m_inner.readAt(offset, length, out);
    }
    void reset() { calls = 0; bytes = 0; }

    unsigned long calls;
    unsigned long long bytes;

private:
    BbifMemorySource m_inner;
};

BbifBlockData paragraph(std::size_t chars)
{
    BbifBlockData b;
    b.type = kBbifBlockParagraph;
    b.text = std::string(chars, 'a');
    return b;
}

BbifBlockData image()
{
    BbifBlockData b;
    b.type = kBbifBlockImage;
    b.resourceId = 1;
    return b;
}

bool openReader(const BbifMemorySink &sink, BbifByteSource *content, BbifByteSource *index,
                BbifReader *reader)
{
    return reader->open(content, index, sink.stylesBin.empty() ? 0 : &sink.stylesBin[0],
                        sink.stylesBin.size());
}

LayoutBlock fakeBlock(unsigned long blockId, int lines, int lineH, int cpPerLine)
{
    LayoutBlock blk;
    blk.blockId = blockId;
    blk.chapterIndex = 0;
    blk.cumCodepoints = blockId * static_cast<unsigned long>(lines * cpPerLine);
    blk.totalCodepoints = static_cast<unsigned long>(lines * cpPerLine);
    blk.marginTopPx = 10;
    blk.marginBottomPx = 10;
    for (int i = 0; i < lines; ++i) {
        LayoutLine line;
        line.blockId = blockId;
        line.startCodepoint = static_cast<unsigned long>(i * cpPerLine);
        line.codepointCount = static_cast<unsigned long>(cpPerLine);
        line.yOffsetPx = i * lineH;
        line.heightPx = lineH;
        line.baselinePx = lineH - 4;
        blk.lines.push_back(line);
    }
    blk.totalHeightPx = lines * lineH;
    return blk;
}

} // namespace

TEST_CASE("opening a chapter that starts with images opens on its first block")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    REQUIRE(writer.addBlock(image()));
    REQUIRE(writer.addBlock(image()));
    REQUIRE(writer.addBlock(paragraph(120)));
    REQUIRE(writer.finish());
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));

    ResolvedTarget start;
    REQUIRE(resolveWindowTarget(reader, 0, 0, 3, WindowTarget::chapterStart(), &start));
    CHECK(start.blockId == 0);   // the first image, not the first paragraph
    CHECK(start.offset == 0);

    // "Find the character at offset 0" is a different request and may land on the paragraph.
    ResolvedTarget byOffset;
    REQUIRE(resolveWindowTarget(reader, 0, 0, 3, WindowTarget::chapterOffset(0), &byOffset));
    CHECK(byOffset.blockId == 2);
    CHECK(byOffset.offset == 0);

    // A block outside the chapter falls back to the chapter start, never to a codepoint search.
    ResolvedTarget stray;
    REQUIRE(resolveWindowTarget(reader, 0, 0, 3, WindowTarget::block(999, 5), &stray));
    CHECK(stray.blockId == 0);
    CHECK(stray.offset == 0);
}

TEST_CASE("a chapter offset becomes an offset inside its block")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    for (int i = 0; i < 4; ++i) {
        REQUIRE(writer.addBlock(paragraph(500)));   // cumulative offsets 0, 500, 1000, 1500
    }
    REQUIRE(writer.finish());
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));

    ResolvedTarget t;
    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterOffset(1050), &t));
    CHECK(t.kind == kTargetBlock);
    CHECK(t.blockId == 2);
    CHECK(t.offset == 50);          // 1,050 in a block that starts at 1,000
    CHECK(t.center.cumCodepoints == 1000);

    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterOffset(1000), &t));
    CHECK(t.blockId == 2);
    CHECK(t.offset == 0);

    // Past the end: the last block, at its end.
    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterOffset(99999), &t));
    CHECK(t.blockId == 3);
    CHECK(t.offset == 500);

    // Both layouts show the same line: the page / scroll position of (block 2, offset 50).
    std::vector<LayoutBlock> blocks;
    for (unsigned long i = 0; i < 4; ++i) {
        blocks.push_back(fakeBlock(i, 5, 30, 100));   // 500 code points per block
    }
    blocks[2].cumCodepoints = 1000;
    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 160);
    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterOffset(1050), &t));
    std::vector<PageSlice> pages;
    int pageIndex = 0;
    REQUIRE(buildPagesForTarget(blocks, cfg, t, &pages, &pageIndex));
    REQUIRE(pageIndex >= 0);
    CHECK(pages[static_cast<std::size_t>(pageIndex)].startBlockId == 2);
    CHECK(pages[static_cast<std::size_t>(pageIndex)].startCodepoint == 0);   // line 0 holds cp 50

    ScrollWindow win;
    win.reset(cfg.viewportHeight, cfg.marginPx);
    win.setBlocks(blocks);
    REQUIRE(win.jumpTo(t.blockId, t.offset));
    unsigned long blk = 0;
    unsigned long cp = 0;
    REQUIRE(win.currentLocation(&blk, &cp, 0));
    CHECK(blk == 2);
    CHECK(cp == 0);
}

TEST_CASE("reading a window costs index reads for the window, not for the chapter before it")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    const unsigned long kBlocks = 12000UL;
    for (unsigned long i = 0; i < kBlocks; ++i) {
        REQUIRE(writer.addBlock(paragraph(1000)));
    }
    REQUIRE(writer.finish());
    REQUIRE(writer.chunkCount() > 100);

    CountingSource content(sink.contentBin);
    CountingSource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    const unsigned long long wholeIndexBytes = static_cast<unsigned long long>(kBlocks) * kBbifIndexRecordBytes;

    const unsigned long centers[3] = { 0UL, kBlocks / 2, kBlocks - 1 };   // start, middle, end
    for (int k = 0; k < 3; ++k) {
        BbifIndexRecord center;
        REQUIRE(reader.readIndexRecord(centers[k], &center));
        index.reset();
        std::vector<BbifIndexRecord> recs;
        REQUIRE(reader.readWindowIndex(0, kBlocks, center.chunkId, 0, 0, &recs));
        INFO("window " << k << " reads " << index.calls << " index calls, " << index.bytes << " bytes");

        // Exactly the blocks of chunks [c-1, c+1], in order, each once.
        REQUIRE(!recs.empty());
        unsigned long expectedFirst = 0;
        unsigned long expectedCount = 0;
        for (unsigned long id = 0; id < kBlocks; id += 1) {
            BbifIndexRecord r;
            REQUIRE(reader.readIndexRecord(id, &r));
            const unsigned long lo = center.chunkId > 0 ? center.chunkId - 1 : 0UL;
            if (r.chunkId >= lo && r.chunkId <= center.chunkId + 1) {
                if (expectedCount == 0) {
                    expectedFirst = id;
                }
                ++expectedCount;
            }
        }
        CHECK(recs.size() == expectedCount);
        CHECK(recs.front().blockId == expectedFirst);
        for (std::size_t i = 1; i < recs.size(); ++i) {
            CHECK(recs[i].blockId == recs[i - 1].blockId + 1);
        }

        // Cost: re-measure only the window read (the brute-force check above used the index too).
        index.reset();
        std::vector<BbifIndexRecord> again;
        REQUIRE(reader.readWindowIndex(0, kBlocks, center.chunkId, 0, 0, &again));
        CHECK(index.bytes < wholeIndexBytes / 8);
        CHECK(index.bytes < 64UL * 1024UL);
        CHECK(index.calls < 100);
    }
}

TEST_CASE("a cancelled window read gives up at the next index read")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    for (int i = 0; i < 400; ++i) {
        REQUIRE(writer.addBlock(paragraph(1000)));
    }
    REQUIRE(writer.finish());
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    struct Local {
        static bool always(void *) { return true; }
    };
    std::vector<BbifIndexRecord> recs;
    CHECK_FALSE(reader.readWindowIndex(0, 400, 1, &Local::always, 0, &recs));
    CHECK(recs.empty());
}

TEST_CASE("stepping forward then back across a window edge repeats and loses no line")
{
    // Window B is what is loaded after the reader stepped past the end of window A.
    std::vector<LayoutBlock> windowA;
    std::vector<LayoutBlock> windowB;
    std::vector<LayoutBlock> windowC;   // the window loaded to step back (centred before B)
    for (unsigned long i = 0; i < 10; ++i) {
        windowA.push_back(fakeBlock(i, 4, 30, 25));
    }
    for (unsigned long i = 10; i < 20; ++i) {
        windowB.push_back(fakeBlock(i, 4, 30, 25));
    }
    for (unsigned long i = 3; i < 13; ++i) {
        windowC.push_back(fakeBlock(i, 4, 30, 25));
    }
    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 190);   // 150px: 5 lines a page

    Paginator paginator;
    std::vector<PageSlice> pagesA;
    REQUIRE(paginator.buildPages(windowA, cfg, &pagesA));
    const PageSlice &lastOfA = pagesA.back();

    // Forward: the page that starts at the block after A.
    std::vector<PageSlice> pagesB;
    int bIndex = 0;
    ResolvedTarget fwd = ResolvedTarget::at(10, 0);
    REQUIRE(buildPagesForTarget(windowB, cfg, fwd, &pagesB, &bIndex));
    const PageSlice &firstOfB = pagesB[static_cast<std::size_t>(bIndex)];
    CHECK(lastOfA.endBlockId == 9);
    CHECK(lastOfA.endCodepoint == 100);
    CHECK(firstOfB.startBlockId == 10);
    CHECK(firstOfB.startCodepoint == 0);

    // Back: the window leaving is B (its first line is block 10); the page that ends right before.
    std::vector<PageSlice> pagesC;
    int cIndex = 0;
    ResolvedTarget back;
    back.kind = kTargetBeforeBlock;
    back.blockId = 10;
    back.offset = 0;
    REQUIRE(buildPagesForTarget(windowC, cfg, back, &pagesC, &cIndex));
    const PageSlice &prev = pagesC[static_cast<std::size_t>(cIndex)];
    CHECK(prev.endBlockId == 9);
    CHECK(prev.endCodepoint == 100);          // ends on the very last line of block 9
    CHECK(!prev.lines.empty());
    // Every line of the page is distinct and none belongs to block 10 or later.
    for (std::size_t i = 0; i < prev.lines.size(); ++i) {
        const std::size_t b = prev.lines[i].blockIdx;
        CHECK(windowC[b].blockId <= 9);
    }
    // The page after `prev` starts exactly where B's first page starts.
    REQUIRE(static_cast<std::size_t>(cIndex) + 1 < pagesC.size());
    CHECK(pagesC[static_cast<std::size_t>(cIndex) + 1].startBlockId == 10);
    CHECK(pagesC[static_cast<std::size_t>(cIndex) + 1].startCodepoint == 0);
}

TEST_CASE("every line of a window lands on exactly one page whatever the anchor")
{
    std::vector<LayoutBlock> blocks;
    for (unsigned long i = 0; i < 12; ++i) {
        blocks.push_back(fakeBlock(i, 3 + static_cast<int>(i % 3), 30, 20));
    }
    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 190);
    Paginator paginator;
    for (unsigned long anchorBlock = 0; anchorBlock < 12; anchorBlock += 3) {
        std::vector<PageSlice> pages;
        int idx = 0;
        REQUIRE(paginator.buildPagesAround(blocks, cfg, anchorBlock, 25, &pages, &idx));
        std::size_t seen = 0;
        std::size_t lastB = 0;
        std::size_t lastL = 0;
        bool first = true;
        for (std::size_t p = 0; p < pages.size(); ++p) {
            for (std::size_t l = 0; l < pages[p].lines.size(); ++l) {
                const PageLineSlice &s = pages[p].lines[l];
                if (!first) {
                    // the next line in reading order, never a repeat and never a gap
                    const bool sameBlockNext = (s.blockIdx == lastB && s.lineIdx == lastL + 1);
                    const bool nextBlock = (s.blockIdx == lastB + 1 && s.lineIdx == 0);
                    CHECK((sameBlockNext || nextBlock));
                }
                lastB = s.blockIdx;
                lastL = s.lineIdx;
                first = false;
                ++seen;
            }
        }
        std::size_t total = 0;
        for (std::size_t b = 0; b < blocks.size(); ++b) {
            total += blocks[b].lines.size();
        }
        CHECK(seen == total);
        // The page at `idx` starts on the line that holds (anchorBlock, 25) = line 1 of its block.
        CHECK(pages[static_cast<std::size_t>(idx)].startBlockId == anchorBlock);
        CHECK(pages[static_cast<std::size_t>(idx)].startCodepoint == 20);
    }
}

TEST_CASE("a stored page start reopens as the first line of a page after a re-chain (BUG-3)")
{
    std::vector<LayoutBlock> blocks;
    for (unsigned long i = 0; i < 12; ++i) {
        blocks.push_back(fakeBlock(i, 4, 30, 25));
    }
    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 190);   // 5 lines a page
    Paginator paginator;

    // Pages chained from block 0: the bookmark is the start of a later page.
    std::vector<PageSlice> first;
    int firstIdx = 0;
    REQUIRE(paginator.buildPagesAround(blocks, cfg, 0, 0, &first, &firstIdx));
    REQUIRE(first.size() > 3);
    const unsigned long markBlock = first[2].startBlockId;
    const unsigned long markCp = first[2].startCodepoint;

    // Reading on re-chains the window from another line (block 7, line 2): the old page start
    // now falls inside a page, so finding the page that holds it shows earlier text on top.
    std::vector<PageSlice> rechained;
    int rechainedIdx = 0;
    REQUIRE(paginator.buildPagesAround(blocks, cfg, 7, 50, &rechained, &rechainedIdx));
    const int holding = paginator.findPageForLocation(rechained, blocks, markBlock, markCp);
    const PageSlice &held = rechained[static_cast<std::size_t>(holding)];
    CHECK((held.startBlockId != markBlock || held.startCodepoint != markCp));

    // The fix: pages rebuilt around the stored start begin exactly there.
    std::vector<PageSlice> reopened;
    int reopenedIdx = 0;
    REQUIRE(buildPagesForTarget(blocks, cfg, ResolvedTarget::at(markBlock, markCp), &reopened,
                                &reopenedIdx));
    CHECK(reopened[static_cast<std::size_t>(reopenedIdx)].startBlockId == markBlock);
    CHECK(reopened[static_cast<std::size_t>(reopenedIdx)].startCodepoint == markCp);
}

TEST_CASE("a scroll stopped by a window edge continues with only the remaining distance")
{
    CHECK(scrollRemainder(500, 100, 300) == 300);
    CHECK(scrollRemainder(-500, 120, 0) == -380);
    CHECK(scrollRemainder(500, 300, 300) == 500);

    // Two windows of the same document: A = blocks 0..9, B = blocks 10..19 (each block 100 px with gap).
    std::vector<LayoutBlock> all;
    for (unsigned long i = 0; i < 20; ++i) {
        all.push_back(fakeBlock(i, 3, 30, 10));
    }
    ReaderStyle rs;
    rs.marginPx = 20;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 220);
    std::vector<LayoutBlock> a(all.begin(), all.begin() + 10);
    std::vector<LayoutBlock> b(all.begin() + 10, all.end());

    ScrollWindow winA;
    winA.reset(cfg.viewportHeight, cfg.marginPx);
    winA.setBlocks(a);
    std::string edge;
    winA.scrollBy(winA.maxScrollY() - 40, &edge);     // 40 px before the end of A
    const int before = winA.scrollY();
    winA.scrollBy(200, &edge);                        // asks 200, only 40 are left
    CHECK(edge == "none");   // an edge is reported only when the window already was at it
    const int remainder = scrollRemainder(200, before, winA.scrollY());
    CHECK(remainder == 160);

    ScrollWindow winB;
    winB.reset(cfg.viewportHeight, cfg.marginPx);
    winB.setBlocks(b);
    REQUIRE(winB.jumpToViewportBottomAt(10));
    const int atEdge = winB.scrollY();
    winB.scrollBy(remainder, &edge);
    // B moved by the remainder only; applying the full 200 would have skipped 40 px of text.
    CHECK(winB.scrollY() - atEdge == 160);
}

TEST_CASE("chapter end, before-block and window boundary requests")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    for (int i = 0; i < 4; ++i) {
        REQUIRE(writer.addBlock(paragraph(500)));
    }
    REQUIRE(writer.finish());
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));

    ResolvedTarget t;
    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterEnd(), &t));
    CHECK(t.kind == kTargetChapterEnd);
    CHECK(t.blockId == 3);
    CHECK(t.offset == 500);
    CHECK(t.center.blockId == 3);

    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::beforeBlock(2), &t));
    CHECK(t.kind == kTargetBeforeBlock);
    CHECK(t.blockId == 2);
    CHECK(t.center.blockId == 1);   // centred on the block that precedes the request
    // Nothing precedes the chapter's first block, and a block outside the chapter is refused.
    CHECK_FALSE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::beforeBlock(0), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::beforeBlock(9), &t));

    REQUIRE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::block(1, 7), &t));
    CHECK(t.blockId == 1);
    CHECK(t.offset == 7);

    // An empty chapter, a missing result and index records that do not exist all fail.
    CHECK_FALSE(resolveWindowTarget(reader, 0, 0, 0, WindowTarget::chapterStart(), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 0, 4, WindowTarget::chapterStart(), 0));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 50, 4, WindowTarget::chapterStart(), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 50, 4, WindowTarget::chapterEnd(), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 50, 4, WindowTarget::beforeBlock(52), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 0, 50, 4, WindowTarget::block(51, 0), &t));
    CHECK_FALSE(resolveWindowTarget(reader, 7, 0, 4, WindowTarget::chapterOffset(1), &t));

    WindowTarget step;
    // Forward from a window that stops short of the chapter end asks for the next block.
    REQUIRE(boundaryStepTarget(1, 0, 1, 0, 4, &step));
    CHECK(step.kind == kTargetBlock);
    CHECK(step.blockId == 2);
    CHECK(step.offset == 0);
    CHECK_FALSE(boundaryStepTarget(1, 2, 3, 0, 4, &step));
    // Backward asks for what precedes the window's first block.
    REQUIRE(boundaryStepTarget(-1, 2, 3, 0, 4, &step));
    CHECK(step.kind == kTargetBeforeBlock);
    CHECK(step.blockId == 2);
    CHECK_FALSE(boundaryStepTarget(-1, 0, 1, 0, 4, &step));
    CHECK_FALSE(boundaryStepTarget(1, 0, 1, 0, 4, 0));
}

TEST_CASE("the chapter-end request shows a full last page")
{
    std::vector<LayoutBlock> blocks;
    for (unsigned long i = 0; i < 6; ++i) {
        blocks.push_back(fakeBlock(i, 4, 30, 25));
    }
    ReaderStyle rs;
    rs.marginPx = 20;
    rs.paged = true;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 400, 190);
    ResolvedTarget end;
    end.kind = kTargetChapterEnd;
    std::vector<PageSlice> pages;
    int pageIndex = -1;
    REQUIRE(buildPagesForTarget(blocks, cfg, end, &pages, &pageIndex));
    REQUIRE(!pages.empty());
    CHECK(pageIndex == static_cast<int>(pages.size()) - 1);
    CHECK(pages.back().endBlockId == 5);
    CHECK(pages.back().endCodepoint == 100);
    CHECK(pages.back().lines.size() > 1);   // packed from the end, not a leftover line

    const std::vector<LayoutBlock> none;
    REQUIRE(buildPagesForTarget(none, cfg, end, &pages, &pageIndex));
    CHECK(pages.empty());
    CHECK(pageIndex == 0);
    CHECK_FALSE(buildPagesForTarget(blocks, cfg, end, 0, &pageIndex));
    CHECK_FALSE(buildPagesForTarget(blocks, cfg, end, &pages, 0));
}

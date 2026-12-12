#ifndef BERRYREADER_CORE_PAGINATOR_H
#define BERRYREADER_CORE_PAGINATOR_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Incremental page slicer (Page mode) and bounded scroll-window
// manager with scrollY delta compensation (Scroll mode).

#include <cstddef>
#include <string>
#include <vector>

#include "textlayout.h"

namespace berryreader {
namespace core {

/** Maximum blocks retained simultaneously in ScrollWindow. */
const std::size_t kMaxScrollWindowBlocks = 48;

/** One line scheduled on a rendered page or visible scroll frame. */
struct PageLineSlice {
    PageLineSlice() : blockIdx(0), lineIdx(0), drawY(0) {}
    PageLineSlice(std::size_t b, std::size_t l, int y) : blockIdx(b), lineIdx(l), drawY(y) {}

    std::size_t blockIdx;
    std::size_t lineIdx;
    int drawY; ///< Top Y pixel relative to viewport top (0..viewportHeight).
};

/** One paginated slice over laid-out blocks. */
struct PageSlice {
    PageSlice();

    unsigned long startBlockId;
    unsigned long startCodepoint;
    unsigned long endBlockId;
    unsigned long endCodepoint;
    std::vector<PageLineSlice> lines;
};

/**
 * Incremental Page-mode slicer over active laid-out blocks (`[chunk-1, chunk, chunk+1]`).
 * Supports direct jump to `(blockId, codepointOffset)` without paginating preceding chapters,
 * and computes honest local/chapter percentages.
 */
class Paginator
{
public:
    /** Packs `blocks` into pages fitting within `config.contentHeight()`. */
    bool buildPages(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                    std::vector<PageSlice> *pages) const;

    /**
     * Returns the 0-based page index containing `(blockId, codepointOffset)`, or 0 if empty.
     */
    int findPageForLocation(const std::vector<PageSlice> &pages,
                            const std::vector<LayoutBlock> &blocks,
                            unsigned long blockId, unsigned long codepointOffset) const;

    /**
     * Builds a single page starting directly at `(blockId, codepointOffset)` without
     * paginating preceding blocks in `blocks`.
     */
    bool buildSinglePageFrom(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                             unsigned long blockId, unsigned long codepointOffset,
                             PageSlice *outPage) const;

    /**
     * Builds the pages of `blocks` around one reading position so that no line is lost or shown
     * twice when the window is replaced by the next one (paginatoraround.cpp). A page starts
     * exactly at the line that holds `(blockId, codepointOffset)`; the pages after it are packed
     * forward from there, and the pages before it are packed backward from that line, each as
     * full as the viewport allows. Going forward and then back across the window edge therefore
     * shows contiguous text on both sides, whatever the page boundaries of the old window were.
     * @param outIndex index in `pages` of the page that starts at the position
     */
    bool buildPagesAround(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                          unsigned long blockId, unsigned long codepointOffset,
                          std::vector<PageSlice> *pages, int *outIndex) const;

    /**
     * Like buildPagesAround(), but the page asked for is the one that ENDS on the line right
     * before `(blockId, codepointOffset)`: the page that precedes what the reader is looking at
     * when `(blockId, codepointOffset)` is the first line of the page on screen. When nothing
     * precedes the position, the first page is returned.
     */
    bool buildPagesEndingBefore(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                                unsigned long blockId, unsigned long codepointOffset,
                                std::vector<PageSlice> *pages, int *outIndex) const;

    /** Packs the pages backward from the last line, so that the last page is as full as possible. */
    bool buildPagesFromEnd(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                           std::vector<PageSlice> *pages) const;

    /**
     * Honest reading progress permille (0..1000) within a chapter using BBIF cumulative
     * code-point offsets (`atEnd` forces 1000).
     */
    static int chapterProgressPermille(const std::vector<LayoutBlock> &blocks,
                                       const PageSlice &page,
                                       unsigned long chapterTotalCodepoints, bool atEnd);

    /** Locates the `(blockIdx, lineIdx)` covering `(blockId, codepointOffset)`. */
    static void locateBlockAndLine(const std::vector<LayoutBlock> &blocks, unsigned long blockId,
                                   unsigned long codepointOffset, std::size_t *outBlockIdx,
                                   std::size_t *outLineIdx);
};

/**
 * Bounded active-block window for continuous Scroll mode.
 * Compensates `scrollY` whenever blocks are prepended or evicted at the top so the
 * visible text never jumps.
 */
class ScrollWindow
{
public:
    ScrollWindow();

    void reset(int viewportHeight, int marginPx);
    void setBlocks(const std::vector<LayoutBlock> &blocks);

    /** Prepends `block` at the top, adding its height to `scrollY` to avoid visual jumps. */
    void prependBlock(const LayoutBlock &block);
    /** Appends `block` at the bottom, evicting top blocks (and adjusting `scrollY`) if full. */
    void appendBlock(const LayoutBlock &block);

    /** Jumps directly so the line containing `(blockId, codepointOffset)` sits at viewport top. */
    bool jumpTo(unsigned long blockId, unsigned long codepointOffset);
    /** Positions `scrollY` so `blockId`'s top edge sits at the bottom edge of the viewport. */
    bool jumpToViewportBottomAt(unsigned long blockId);

    /**
     * Scrolls vertically by `deltaY` pixels (positive = down, negative = up), clamping to
     * `[0, maxScrollY()]` and reporting `"start"`, `"end"`, or `"none"` when hitting an edge.
     */
    int scrollBy(int deltaY, std::string *outEdge);

    int scrollY() const { return m_scrollY; }
    int totalHeightPx() const;
    int maxScrollY() const;
    int blockCount() const { return static_cast<int>(m_blocks.size()); }
    const LayoutBlock *blockAt(std::size_t idx) const;

    /**
     * The window's own block list. The `blockIdx` of every `PageLineSlice` returned by
     * `visibleLines` is an index into THIS list, never into the chapter's block list (the window
     * may start at chapter block k > 0), so draw and hit-test against it.
     */
    const std::vector<LayoutBlock> &blocks() const { return m_blocks; }

    /** Reports the top-most visible `(blockId, codepointOffset, cumCodepoints)` in the viewport. */
    bool currentLocation(unsigned long *blockId, unsigned long *codepointOffset,
                         unsigned long *cumCodepoints) const;

    /** Collects all lines intersecting the visible viewport `[scrollY, scrollY + viewportHeight)`. */
    void visibleLines(std::vector<PageLineSlice> *out) const;

private:
    int blockStartY(std::size_t idx) const;
    int interBlockGap(std::size_t prevIdx, std::size_t nextIdx) const;
    void recomputeOffsets();

    int m_viewportHeight;
    int m_marginPx;
    int m_scrollY;
    std::vector<LayoutBlock> m_blocks;
    std::vector<int> m_blockTops;
    int m_totalHeight;
};

} // namespace core
} // namespace berryreader

#endif

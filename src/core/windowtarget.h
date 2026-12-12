#ifndef BERRYREADER_CORE_WINDOWTARGET_H
#define BERRYREADER_CORE_WINDOWTARGET_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// What the native reader asks of a chunk window: "open the chapter",
// "find the character at an offset", "this block" and "what comes before this block" are different
// requests that used to share one pair of numbers (block id, code point), which made a chapter that
// starts with images open on its first paragraph and made a chapter offset be read as an offset
// inside a block.

#include <cstddef>
#include <vector>

#include "bbifreader.h"
#include "paginator.h"
#include "textlayout.h"

namespace berryreader {
namespace core {

/** The kinds of request a window can be loaded for. */
enum WindowTargetKind {
    kTargetChapterStart = 0,  ///< Open the chapter: its first block, whatever it is (an image too).
    kTargetBlock,             ///< A block and an offset inside that block (bookmarks, anchors, TOC).
    kTargetChapterOffset,     ///< The character at an offset counted from the start of the chapter.
    kTargetChapterEnd,        ///< The last page / bottom of the chapter.
    kTargetBeforeBlock        ///< The content that stands right before the first line of a block.
};

/** One request. Build it with the named constructors. */
struct WindowTarget {
    WindowTarget() : kind(kTargetChapterStart), blockId(0), offset(0) {}

    static WindowTarget chapterStart();
    static WindowTarget block(unsigned long blockId, unsigned long offsetInBlock);
    static WindowTarget chapterOffset(unsigned long offsetFromChapterStart);
    static WindowTarget chapterEnd();
    static WindowTarget beforeBlock(unsigned long blockId);

    WindowTargetKind kind;
    unsigned long blockId;
    unsigned long offset;
};

/** A request turned into the window to read and the position to show. */
struct ResolvedTarget {
    ResolvedTarget() : kind(kTargetBlock), blockId(0), offset(0) {}

    /** A position inside the window already loaded (relayout, style or font change). */
    static ResolvedTarget at(unsigned long blockId, unsigned long offsetInBlock);

    /** Index record of the block whose chunk is the centre of the window `[chunk-1, chunk+1]`. */
    BbifIndexRecord center;
    /** kTargetBlock (block + offset inside it), kTargetChapterEnd or kTargetBeforeBlock. */
    WindowTargetKind kind;
    unsigned long blockId;
    unsigned long offset;   ///< Always counted inside `blockId`, never from the chapter start.
};

/**
 * Resolves a request inside one chapter `[firstBlock, firstBlock + blockCount)`.
 * kTargetBlock with a block outside the chapter falls back to the chapter start.
 * @return false when the chapter is empty or an index read failed, or for kTargetBeforeBlock when
 *         nothing precedes the block in the chapter
 */
bool resolveWindowTarget(const BbifReader &reader, unsigned long chapterIndex,
                         unsigned long firstBlock, unsigned long blockCount,
                         const WindowTarget &target, ResolvedTarget *out);

/**
 * The request a page step makes when it runs past the edge of the loaded window: forward
 * (dir > 0) asks for the block after the window's last block, backward for what precedes the
 * window's first block.
 * @return false when the window already touches that end of the chapter
 */
bool boundaryStepTarget(int dir, unsigned long windowFirstBlock, unsigned long windowLastBlock,
                        unsigned long chapterFirstBlock, unsigned long chapterBlockCount,
                        WindowTarget *out);

/**
 * The distance a scroll still has to cover in the next window after an edge stopped it:
 * `requested` minus what the window really scrolled (`scrollBefore` -> `scrollAfter`).
 * Applying the full `requested` again would skip the part that was already covered.
 */
int scrollRemainder(int requested, int scrollBefore, int scrollAfter);

/**
 * Packs the laid-out blocks of the loaded window into pages around `target` and returns the page
 * to show: the page that starts at the block position (kTargetBlock), the last page
 * (kTargetChapterEnd) or the page that ends right before the block (kTargetBeforeBlock).
 */
bool buildPagesForTarget(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                         const ResolvedTarget &target, std::vector<PageSlice> *pages,
                         int *pageIndex);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_LINKHIT_H
#define BERRYREADER_CORE_LINKHIT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Where the links of one drawn page are, so that a tap can be matched against the frame the user
// sees without asking the worker thread.

#include <cstddef>
#include <vector>

#include "bbifformat.h"
#include "paginator.h"
#include "textlayout.h"

namespace berryreader {
namespace core {

/** Largest number of link boxes of one frame. */
const std::size_t kMaxLinkBoxes = 128;
/** How far from the drawn text a finger still hits a link (footnote marks are tiny). */
const int kLinkTouchSlopPx = 24;

/** The box of one link run in frame pixels, and where it leads. */
struct LinkBox {
    LinkBox() : x(0), y(0), width(0), height(0), chapterIndex(kBbifNoChapter),
                blockId(kBbifNoBlock), codepointOffset(0) {}

    int x;
    int y;
    int width;
    int height;
    unsigned long chapterIndex;
    unsigned long blockId;          ///< kBbifNoBlock: the top of the chapter.
    unsigned long codepointOffset;  ///< Inside `blockId`.
};

/**
 * The boxes of the link runs on the drawn `lines`. `rawBlocks` are the blocks the layout was made
 * from: they hold the targets. Links without a place inside the book give no box.
 */
void collectLinkBoxes(const std::vector<LayoutBlock> &blocks,
                      const std::vector<BbifBlockData> &rawBlocks,
                      const std::vector<PageLineSlice> &lines, int marginPx,
                      std::vector<LinkBox> *out);

/** Index of the box nearest to (x, y) that is at most `slopPx` away, or -1. */
int findLinkBox(const std::vector<LinkBox> &boxes, int x, int y, int slopPx);

} // namespace core
} // namespace berryreader

#endif

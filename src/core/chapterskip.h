#ifndef BERRYREADER_CORE_CHAPTERSKIP_H
#define BERRYREADER_CORE_CHAPTERSKIP_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Chapters with no layout content (a cover made of an SVG image, a blank page, an image the
// parser dropped) must not make a book unopenable: the reader opens the nearest chapter that has
// blocks. This file decides which one; the engine supplies the block counts.

#include <string>

namespace berryreader {
namespace core {

/** Number of blocks of a chapter, as the reader's content index knows it. */
class ChapterBlockCounts {
public:
    virtual ~ChapterBlockCounts() {}

    /**
     * @param chapter 0-based chapter index (always in range when called by findReadableChapter)
     * @return the number of blocks; 0 for an empty chapter and for a chapter with no index record
     */
    virtual unsigned long blockCount(int chapter) const = 0;
};

/**
 * Nearest chapter with at least one block, starting at `start` itself and walking in one direction.
 *
 * @param counts       block count per chapter
 * @param start        chapter to try first (included in the walk)
 * @param direction    < 0 walks backwards, otherwise forwards
 * @param chapterCount number of chapters of the book
 * @return the chapter index, or -1 when the walk finds none, `chapterCount` is not positive or
 *         `start` is outside 0..chapterCount-1
 */
int findReadableChapter(const ChapterBlockCounts &counts, int start, int direction,
                        int chapterCount);

/** Why opening a chapter failed (the reason strings are fixed; they never carry book text). */
enum OpenFailKind {
    kOpenFailNone,               ///< No failure.
    kOpenFailNoReadableChapter,  ///< The book (or the travel direction) has no chapter with content.
    kOpenFailLayout,             ///< The content was read but could not be laid out or shown.
    kOpenFailDamaged             ///< The content or its index could not be read (rebuild may help).
};

/**
 * Fixed reason string carried by NativeReaderEngine::openFailed for a failure kind
 * ("no readable chapter", "layout failed", "file damaged"; "" for kOpenFailNone).
 */
const char *openFailReason(OpenFailKind kind);

/**
 * Inverse of openFailReason().
 * @return the kind whose reason string equals `reason`; kOpenFailNone for any other text
 *         (including "" and a free-text error from the content store)
 */
OpenFailKind openFailKindFromReason(const std::string &reason);

} // namespace core
} // namespace berryreader

#endif

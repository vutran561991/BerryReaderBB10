#ifndef BERRYREADER_CORE_BOOKPROGRESS_H
#define BERRYREADER_CORE_BOOKPROGRESS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Whole-book reading progress: prefix sums over the code points of every
// chapter, so the footer, Go to, Contents and Bookmarks all show the same number for the same
// place. Positions are in permille (0..1000); chapters and offsets are logical, never pages.

#include <cstddef>
#include <vector>

namespace berryreader {
namespace core {

/** Whole-book progress over the chapters of the reading order. */
class BookProgress {
public:
    /** An empty book: nothing is known. */
    BookProgress();

    /** @param chapterCodepoints code points of each chapter in spine order (empty chapters allowed) */
    explicit BookProgress(const std::vector<unsigned long> &chapterCodepoints);

    /** Number of chapters. */
    std::size_t chapterCount() const;

    /** Code points of the whole book. */
    unsigned long totalCodepoints() const;

    /** True when the book has at least one code point; otherwise no percent can be shown. */
    bool known() const;

    /**
     * Whole-book position of a place given as a chapter permille.
     * @param spine           chapter index; below 0 counts as 0, past the last chapter as the end
     * @param chapterPermille position inside the chapter, clamped to 0..1000
     * @return 0..1000, or -1 when the book is not known (total is zero)
     */
    int bookPermille(int spine, int chapterPermille) const;

    /**
     * Whole-book position of a code point inside a chapter.
     * @param spine           chapter index; below 0 counts as 0, past the last chapter as the end
     * @param codepointInChapter offset in the chapter, clamped to the chapter length
     * @return 0..1000, or -1 when the book is not known
     */
    int bookPermilleAt(int spine, unsigned long codepointInChapter) const;

    /**
     * The inverse: the place that a whole-book permille points at.
     * @param permille          clamped to 0..1000
     * @param spine             receives the chapter index
     * @param codepointInChapter receives the offset in that chapter. 1000 gives the end of the
     *                           last chapter that has text. Empty chapters are never returned.
     * @return false (outputs untouched) when the book is not known
     */
    bool locate(int permille, int *spine, unsigned long *codepointInChapter) const;

private:
    /** Code points before chapter `spine` (clamped to 0..chapterCount). */
    unsigned long before(int spine) const;

    std::vector<unsigned long> m_chapters;
    std::vector<unsigned long> m_prefix;  ///< m_prefix[i] = code points before chapter i; one extra entry = total.
};

} // namespace core
} // namespace berryreader

#endif

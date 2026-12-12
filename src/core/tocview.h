#ifndef BERRYREADER_CORE_TOCVIEW_H
#define BERRYREADER_CORE_TOCVIEW_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The table of contents the reader shows: stored TOC rows mapped onto the
// chapters of the reading order, or one entry per chapter when a book has no usable TOC
// (TXT and MOBI 6 books, EPUBs without nav/NCX).

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** One stored `toc` row: `href` is a chapter href, optionally followed by "#fragment". */
struct TocRow {
    TocRow() : level(0) {}
    TocRow(int l, const std::string &t, const std::string &h) : level(l), title(t), href(h) {}

    int level;
    std::string title;
    std::string href;
};

/** One entry of the shown table of contents. */
struct TocItem {
    TocItem() : level(0), spineIndex(0) {}

    int level;              ///< 0..kMaxTocLevel, for indentation.
    std::string title;      ///< Empty: the UI shows "Chapter n" (n = spineIndex + 1).
    int spineIndex;         ///< Chapter to open.
    std::string fragment;   ///< Element id inside the chapter (core::isSafeIdentifier), or empty.
};

/** Deepest indentation level shown. */
const int kMaxTocLevel = 8;

/**
 * The entries to show. Each stored row whose path (the part before '#') is exactly one of
 * `chapterHrefs` becomes an entry at that spine index; other rows are skipped. A fragment that
 * is not a safe identifier is dropped (the entry opens the chapter at its top). An empty title
 * takes the chapter's title. When no row resolves, every chapter becomes one entry (level 0,
 * the chapter's title, which may be empty).
 *
 * @param rows          stored rows in TOC order
 * @param chapterHrefs  chapter hrefs in spine order
 * @param chapterTitles chapter titles in spine order (missing entries count as empty)
 */
std::vector<TocItem> buildTocItems(const std::vector<TocRow> &rows,
                                   const std::vector<std::string> &chapterHrefs,
                                   const std::vector<std::string> &chapterTitles);

} // namespace core
} // namespace berryreader

#endif

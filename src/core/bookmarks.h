#ifndef BERRYREADER_CORE_BOOKMARKS_H
#define BERRYREADER_CORE_BOOKMARKS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Bookmark rules: a bookmark is an anchor (chapter href, spine index,
// character offset, snippet, content version), never a page or a pixel, so it lands on the
// same sentence after a font or layout change.

#include <string>
#include <vector>

#include "anchor.h"

namespace berryreader {
namespace core {

/** Most bookmarks one book may hold [GUESS: tune; keeps the list and its query bounded]. */
const std::size_t kMaxBookmarksPerBook = 500;

/** Longest preview text shown for a bookmark (bytes of UTF-8; the snippet is shorter). */
const std::string::size_type kBookmarkPreviewMax = kAnchorSnippetMax;

/** What happens to a request to bookmark the current position. */
enum BookmarkAddResult {
    kBookmarkAdded,       ///< Stored.
    kBookmarkDuplicate,   ///< This very position (chapter, text, offset) is already bookmarked.
    kBookmarkLimit,       ///< The book already holds kMaxBookmarksPerBook bookmarks.
    kBookmarkNoPosition,  ///< No usable position: no chapter href or content version yet.
    kBookmarkFailed       ///< The database refused the write (set by the caller, not decided here).
};

/**
 * Decides whether `candidate` may be stored next to the book's `existing` bookmarks.
 * Checked in this order: a position without chapter href or content version (nothing was
 * measured yet) is refused; the same chapter href, content version and offset as an existing
 * bookmark is a duplicate; then the per-book limit.
 */
BookmarkAddResult decideBookmarkAdd(const std::vector<Anchor> &existing, const Anchor &candidate);

/**
 * Text shown for a bookmark, from its (untrusted, stored) snippet: control characters and
 * runs of white space become one space, leading and trailing spaces go, and the result is cut
 * to kBookmarkPreviewMax bytes on a UTF-8 character boundary. Empty when nothing is left.
 */
std::string bookmarkPreview(const std::string &snippet);

/** Stable English name of a result, for the log ("added", "duplicate", ...). */
const char *bookmarkAddResultName(BookmarkAddResult result);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_LIBRARYPOLICY_H
#define BERRYREADER_CORE_LIBRARYPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The decisions of the library screen: the stored view and sort choices,
// the search text, the reading percentage and how a new book list differs from the shown one.

#include <string>
#include <vector>

#include "availability.h"

namespace berryreader {
namespace core {

/** `preferences` key of the view choice (value `libraryViewName`). */
extern const char *const kPrefLibraryView;
/** `preferences` key of the sort choice (value `librarySortName`). */
extern const char *const kPrefLibrarySort;

/** Target width of one grid cell in pixels; the column count follows the list width. */
const int kLibraryGridTargetCellPx = 290;
/** Fewest grid columns (also the default before the list has been measured). */
const int kLibraryGridMinColumns = 3;
/** Most grid columns. */
const int kLibraryGridMaxColumns = 6;
/** Longest search text in bytes; longer text is cut (at a character boundary). */
const int kMaxSearchBytes = 100;

/** Order of the library. Default: kSortRecent (the book read last comes first). */
enum LibrarySort {
    kSortRecent,   ///< Read last first; books never opened follow, newest added first.
    kSortTitle,    ///< Title A to Z (case-insensitive for ASCII letters).
    kSortAdded     ///< Newest added first.
};

/** Shape of the library list. Default: kViewGrid. */
enum LibraryView {
    kViewGrid,
    kViewList
};

/**
 * Grid columns for a measured list width: round(widthPx / kLibraryGridTargetCellPx) clamped to
 * [kLibraryGridMinColumns, kLibraryGridMaxColumns]. A zero or negative width gives the minimum.
 * Monotonic non-decreasing in the width.
 */
int libraryGridColumns(int widthPx);

/** Name stored in `preferences`: "recent", "title" or "added". */
const char *librarySortName(LibrarySort sort);
/** Parses a stored name; an empty or unknown name gives kSortRecent. */
LibrarySort parseLibrarySort(const std::string &name);
/** Name stored in `preferences`: "grid" or "list". */
const char *libraryViewName(LibraryView view);
/** Parses a stored name; an empty or unknown name gives kViewGrid. */
LibraryView parseLibraryView(const std::string &name);

/**
 * Cleans the text typed in the search field: leading and trailing white space removed, at most
 * kMaxSearchBytes bytes (never cutting a UTF-8 character in half).
 */
std::string normaliseSearch(const std::string &text);

/**
 * The SQL `LIKE` pattern that finds `text` anywhere in a column: `%text%` with `%`, `_` and the
 * escape character `\` in `text` escaped, so the user's text is only ever literal. The query
 * must say `ESCAPE '\'`. Returns an empty string for an empty `text` (no filter).
 */
std::string searchLikePattern(const std::string &text);

/**
 * How far into a book the stored reading position is, in whole percent. The chapter character
 * counts are estimates made at import and the offset is measured on the rendered
 * text, so the result is approximate; it is only for display.
 *
 * @param totalChars   characters in all chapters
 * @param charsBefore  characters in the chapters before the stored one
 * @param chapterChars characters in the stored chapter
 * @param offset       stored offset inside that chapter (may be larger than `chapterChars`)
 * @return 0..100, or -1 when the book has no characters
 */
int readingPercent(long long totalChars, long long charsBefore, long long chapterChars,
                   long long offset);

/**
 * The percent the library shows for a book with a stored position. The native reader stores the
 * whole-book percent it showed (books.progress, from the BBIF code-point counts); that one wins so
 * the library and the reader footer agree. Positions saved before it was stored (progress 0) and
 * positions without a BBIF anchor fall back to the estimate from the import-time counts.
 *
 * @param hasNativePosition the stored position has a BBIF anchor (reading_state.bbif_generation)
 * @param storedPercent     books.progress
 * @param estimatedPercent  readingPercent() of the same position, or -1
 * @return 0..100, or -1 when nothing is known
 */
int libraryReadingPercent(bool hasNativePosition, int storedPercent, int estimatedPercent);

/** How a freshly loaded list differs from the one shown. */
enum LibraryChange {
    kChangeNone,      ///< Same books in the same order: only fields of single rows may differ.
    kChangeRemoved,   ///< Exactly one book is gone; `*row` is its index in the old list.
    kChangeReset      ///< Anything else: the whole list is replaced.
};

/**
 * Compares the ids of the shown list with the new list so the model can announce a single
 * row change instead of resetting the whole list.
 *
 * @param row set to the removed row when kChangeRemoved is returned (may be null)
 */
LibraryChange classifyLibraryChange(const std::vector<std::string> &oldIds,
                                    const std::vector<std::string> &newIds, int *row);

/**
 * Which books the list shows (four values).
 * The filter works on the display state, so it also sees "not available",
 * which is computed at runtime and never stored. Not stored in preferences.
 */
enum LibraryFilter {
    kFilterAll,         ///< Every book.
    kFilterReady,       ///< Only books that can be opened now.
    kFilterProcessing,  ///< Books queued, being processed, paused or failed (work not finished).
    kFilterUnavailable  ///< Only books whose file is not available now.
};

/**
 * Name of a filter: "all", "ready", "processing" or "unavailable". "processing" matches four
 * display states (queued, processing, paused, failed); the other filters match one state each.
 */
const char *libraryFilterName(LibraryFilter filter);
/** Parses a name; an empty, unknown or old name ("notready", "queued", "paused", "failed") gives kFilterAll. */
LibraryFilter parseLibraryFilter(const std::string &name);
/** True when a book with this display state is shown under `filter`. */
bool libraryFilterMatches(LibraryFilter filter, DisplayState display);

/**
 * The display state of a book: its stored state name ("QUEUED", ..., an unknown name counts as
 * FAILED) and whether its file is available now. A missing file wins over every state.
 */
DisplayState libraryDisplayState(const std::string &stateName, bool available);
/** Name of a display state for the QML items: "ready", "queued", "processing", "paused", "failed" or "unavailable". */
const char *libraryDisplayName(DisplayState display);
/** True when the item is drawn greyed: every state except ready. */
bool libraryDisplayIsGrey(DisplayState display);
/** True only for the item being processed: it alone may show a spinner (never queued or paused). */
bool libraryDisplayHasSpinner(DisplayState display);

/** The tag drawn in the top-right corner of a cover in the grid. */
enum LibraryCornerTag {
    kCornerNone,      ///< No tag (every state but ready).
    kCornerNew,       ///< Ready, not started ("New").
    kCornerPercent,   ///< Ready, 1..99 percent read ("N%").
    kCornerFinished   ///< Ready, 100 percent read ("Finished").
};

/**
 * Corner tag of a book: none unless the book is ready; then New below 1 percent (including -1,
 * unknown), Percent for 1..99 and Finished from 100.
 */
LibraryCornerTag libraryCornerTag(DisplayState display, int progress);

/** How many books are in each stored state (for "3 of 10 ready" and the failure count). */
struct LibraryCounts {
    LibraryCounts() : ready(0), queued(0), processing(0), paused(0), failed(0) {}
    int ready;
    int queued;
    int processing;
    int paused;
    int failed;
    /** All books. */
    int total() const { return ready + queued + processing + paused + failed; }
    /** Books waiting for, or in, a build (queued, processing or paused). */
    int pending() const { return queued + processing + paused; }
};

/** Adds `count` books of the stored state `stateName` (an unknown name counts as failed). */
void addLibraryCount(LibraryCounts *counts, const std::string &stateName, int count);

/** Shortest time between two progress updates sent to the list: about 3 per second (2 to 4 Hz is acceptable). */
const int kProgressMinIntervalMs = 300;

/**
 * Whether a new build percent is sent to the list now. The percent is clamped to 0..100; an
 * unchanged value is never sent, 0 and 100 (start and end of a build) always are, and otherwise at
 * most one update per `minIntervalMs`. A clock that went backwards (negative `msSinceLast`) sends.
 *
 * @param lastPublished percent last sent, or -1 when none was sent for this book
 * @param msSinceLast   milliseconds since that send
 */
bool shouldPublishProgress(int lastPublished, int percent, long long msSinceLast, int minIntervalMs);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_READINGPLAN_H
#define BERRYREADER_CORE_READINGPLAN_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The decisions of a reading session: which chapter to open for a stored
// position, which chapter follows a page turn at the edge of one, and the save delay.

#include <string>
#include <vector>

#include "bookstate.h"
#include "importpolicy.h"

#include "anchor.h"

namespace berryreader {
namespace core {

/**
 * The reading position is saved at most this long after it changed (debounce),
 * and at once when the app is paused or the reader closes.
 */
const int kPositionSaveDelayMs = 2000;

/**
 * Offset that means "the end of the chapter". It is only ever passed to the page's goTo,
 * which clamps it to the last character, so a backwards page turn from the next chapter lands
 * on the last page.
 */
const int kReadingOffsetEnd = kAnchorMaxOffset;

/** Why a book could not be opened for reading. */
enum ReadingError {
    kReadingOk,
    kReadingNoSuchBook,       ///< No row with this id (or the id is not a UUID).
    kReadingNotReady,         ///< The book is not READY, or its content/ was never built.
    kReadingNoChapters,       ///< The book has no chapter.
    kReadingChapterUnreadable,///< The chapter file is missing, too large or cannot be read.
    kReadingDatabase,         ///< The database could not be opened or queried.
    kReadingNoReadableText,   ///< No chapter of the book has any text to show (rebuilding cannot help).
    kReadingLayoutFailed,     ///< The chapter's content was read but cannot be laid out (rebuilding cannot help).
    kReadingFilesMissing,     ///< Neither the built content nor the original file of the book exists (rebuilding cannot help).
    kReadingBuilding,         ///< The book is QUEUED, PROCESSING or PAUSED in the queue; it opens when READY.
    kReadingBuildFailed,      ///< The queue gave up on the book (FAILED); Retry is the way on.
    kReadingUnavailable       ///< The book file is not available (SD card removed, file moved or changed).
};

/**
 * Chapter to open for a stored position. The href is tried first (it survives a rebuilt
 * content/ that changed the spine order), then the spine index when it is in range, then
 * the first chapter.
 *
 * @param hrefs      chapter hrefs in spine order
 * @param href       stored chapter href (may be empty: no stored position)
 * @param spineIndex stored spine index
 * @return an index into `hrefs`, or -1 when `hrefs` is empty
 */
int resolveChapterIndex(const std::vector<std::string> &hrefs, const std::string &href,
                        int spineIndex);

/**
 * The chapter a page turn at the edge of `current` leads to.
 *
 * @param current   index of the chapter on screen
 * @param count     number of chapters
 * @param direction < 0 backwards, otherwise forwards
 * @return the neighbouring index, or -1 at the first or last chapter (or when `current`
 *         is outside 0..count-1)
 */
int adjacentChapter(int current, int count, int direction);

/**
 * The error a failed native open reports to the user.
 *
 * @param reason the fixed reason string of core::openFailReason carried by the engine's openFailed
 * @return kReadingNoReadableText for "no readable chapter", kReadingLayoutFailed for "layout
 *         failed", and kReadingChapterUnreadable for "file damaged" and for any other text (a
 *         content store error): damage is the only case where a rebuild may help
 */
ReadingError readingErrorForOpenFail(const std::string &reason);

/**
 * The error a failed on-open BBIF preparation reports to the user.
 *
 * @param importError the preparation's import error (kImportErrorNoOriginal: no original file)
 * @param parseError the builder's own error (kParseErrorNoContent: no chapter has any text)
 * @return kReadingFilesMissing without an original, kReadingNoReadableText when no chapter has
 *         text (a rebuild gives the same content), kReadingChapterUnreadable otherwise
 */
ReadingError readingErrorForPrepFail(ImportError importError, ParseError parseError);

/**
 * Why the reader refuses a book that is not openable: the reader opens READY
 * books only and never builds. Anything that is not READY, available and in possession of an active
 * BBIF generation gets a reason; kReadingOk means "open it" (the platform still audits the
 * generation). An unavailable file wins over every book state, as in the library display.
 *
 * @param state         the stored book state
 * @param available     the runtime availability of the book file (core::Availability == kAvailable)
 * @param hasGeneration the book has an active BBIF generation of the current format version
 * @return kReadingOk, kReadingUnavailable, kReadingBuilding (QUEUED, PROCESSING, PAUSED),
 *         kReadingBuildFailed (FAILED) or kReadingNotReady (READY without a generation: it must be
 *         queued again)
 */
ReadingError readingErrorForRefusal(BookState state, bool available, bool hasGeneration);

/**
 * Whether the user should be offered "Rebuild content" for this error. False for
 * kReadingNoReadableText and kReadingLayoutFailed (a rebuild reproduces the same content) and for
 * kReadingFilesMissing (there is no original to rebuild from), true for every other error.
 */
bool readingErrorOffersRebuild(ReadingError error);

} // namespace core
} // namespace berryreader

#endif

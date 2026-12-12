#ifndef BERRYREADER_CORE_DELETEPLAN_H
#define BERRYREADER_CORE_DELETEPLAN_H
// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// What a delete may do and in which order. The platform
// applies the steps; this file decides, so the rules (never the user's file in the wrong flow, the
// open book is never deleted, the row goes before the files) are host-tested.
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Which delete the user asked for. */
enum DeleteFlow {
    kDeleteKeepFile,      ///< Remove the book from the library; the file in the folder stays.
    kDeleteWithFile,      ///< Confirmed delete of the book file in the user's folder too.
    kDeleteMissingFile    ///< The file is gone; remove everything else for the book.
};

/** One step of a delete, in the order they must run. */
enum DeleteStep {
    kStepStopJob,         ///< Cancel the book's running job and wait until it ended.
    kStepRemoveRow,       ///< Delete the database row (jobs, sources, chapters, positions, bookmarks cascade).
    kStepRemoveDerived,   ///< Remove library/<id>, covers/<id>, BBIF/<id> and BBIF/.staging/<id>.
    kStepRemoveUserFile   ///< Delete the book file in the user's folder (kDeleteWithFile only, file present).
};

/** Whether the delete may go on. */
enum DeleteVerdict {
    kDeleteGo,            ///< Run `steps`.
    kDeleteRefusedOpen    ///< The reader has the book open: nothing is deleted until it closes.
};

/** The plan for one book. */
struct DeletePlan {
    DeletePlan() : verdict(kDeleteRefusedOpen) {}
    DeleteVerdict verdict;
    std::vector<DeleteStep> steps;   ///< Empty when refused.
};

/**
 * Plans the delete of one book. The row is removed BEFORE the files (a crash leaves orphans that the
 * startup sweep removes, never a listed book without files). The user's file is removed last and
 * only in the kDeleteWithFile flow when the file is present: in the other flows it is never touched.
 * @param bookIsOpen   the open-book registry names this book
 * @param jobIsRunning the queue is building this book right now
 * @param fileAvailable the book file is present and readable
 */
DeletePlan planBookDelete(DeleteFlow flow, bool bookIsOpen, bool jobIsRunning, bool fileAvailable);

/**
 * True when a folder may be removed: none of `bookIds` (the books whose only sources are in the
 * folder) is the open book. `openBookId` is empty when no book is open.
 */
bool mayRemoveFolder(const std::vector<std::string> &bookIds, const std::string &openBookId);

} // namespace core
} // namespace berryreader

#endif

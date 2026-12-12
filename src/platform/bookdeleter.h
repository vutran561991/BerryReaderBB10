#ifndef BERRYREADER_PLATFORM_BOOKDELETER_H
#define BERRYREADER_PLATFORM_BOOKDELETER_H

#include <QtCore/QString>

#include "core/deleteplan.h"
#include "storagepaths.h"

/** How BookDeleter::remove ended. */
enum BookDeleteStatus {
    kBookDeleted,         ///< The row is gone and the derived data was removed (see `userFileRemoved`).
    kBookDeleteNoBook,    ///< No such book: nothing to do.
    kBookDeleteIsOpen,    ///< The reader has the book open: nothing was changed.
    kBookDeleteJobStuck,  ///< The running job did not stop in time: nothing was changed.
    kBookDeleteError      ///< The row could not be removed: see `error`.
};

/** Result of BookDeleter::remove. */
struct BookDeleteOutcome {
    BookDeleteOutcome() : status(kBookDeleteError), userFileRemoved(false) {}
    BookDeleteStatus status;
    bool userFileRemoved;   ///< kDeleteWithFile only: the book file in the user's folder was deleted.
    QString error;          ///< English detail for the log.
};

/**
 * Applies core::planBookDelete: stop the book's running job, delete the
 * database row, remove `library/<id>`, `covers/<id>`, `BBIF/<id>` and `BBIF/.staging/<id>`, and, only
 * in the kDeleteWithFile flow when the file is present, the user's file last. The row goes first, so
 * a crash leaves orphan folders that the startup sweep removes, never a listed book without files.
 * The book the reader has open is refused (OpenBookRegistry). Blocking: never on the UI thread. The
 * connection must belong to the calling thread.
 */
class BookDeleter
{
public:
    /** How long a delete waits for the running job of the book to end. */
    static const int kJobStopTimeoutMs = 15000;

    /**
     * Deletes one book. In the kDeleteKeepFile and kDeleteMissingFile flows the user's file is never
     * touched. Only the copy the library reads (the resolved source) is deleted in the
     * kDeleteWithFile flow; another copy of the same book stays and registers again at the next scan.
     */
    static BookDeleteOutcome remove(const StoragePaths &paths, const QString &connectionName,
                                    const QString &bookId, berryreader::core::DeleteFlow flow);
};

#endif

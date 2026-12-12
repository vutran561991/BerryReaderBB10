#ifndef BERRYREADER_PLATFORM_BBIFINTEGRITY_H
#define BERRYREADER_PLATFORM_BBIFINTEGRITY_H

#include <QtCore/QString>

#include "bbifaudit.h"
#include "bookrepository.h"
#include "core/bbifvalidate.h"
#include "storagepaths.h"

/** What BbifIntegrity::check decided. */
enum BbifIntegrityVerdict {
    kIntegrityTrusted,       ///< The active generation passed the audit.
    kIntegrityNoGeneration,  ///< The book has no active generation (nothing to audit).
    kIntegrityCorrupt,       ///< The audit failed and the book was put back in the queue.
    kIntegrityError          ///< The book or the database could not be read or written.
};

/** Result of BbifIntegrity::check. */
struct BbifIntegrityResult {
    BbifIntegrityResult() : verdict(kIntegrityError), queued(false) {}

    BbifIntegrityVerdict verdict;
    BbifAuditResult audit;   ///< The audit that decided (empty for kIntegrityNoGeneration).
    bool queued;             ///< The book is QUEUED with a job row for the rebuild.
    QString detail;          ///< English detail for the log.
};

/**
 * Applies the audit to a stored book: a book whose active generation does not
 * match the digests kept in the private database, or whose folder breaks the structural rules,
 * is "corrupt": it becomes QUEUED (state_error `bbif_<reason>`) with a job row, so the queue
 * rebuilds it, and it is never opened meanwhile (openable needs READY). The old generation stays
 * on disk and `active_generation` is not cleared: the activation of the new one
 * replaces it, and the sweep removes it afterwards. Nothing outside BBIF/<id>/ is touched.
 *
 * The state, the job row and the attempt count change in ONE transaction. The queue worker
 * is the reader of that job row.
 *
 * Blocking work: never on the UI thread. The connection must belong to the calling thread.
 */
class BbifIntegrity
{
public:
    BbifIntegrity(const StoragePaths &paths, const QString &connectionName);

    /** Audits the active generation of `bookId` (quick mode, or full when `full`) and queues a rebuild on failure. */
    BbifIntegrityResult check(const QString &bookId, bool full = false);

    /**
     * Puts `bookId` back in the queue for a rebuild: state QUEUED with `errorCode` in
     * `state_error`, and a job row (inserted, or reset to QUEUED). A job that was waiting keeps its
     * place; a READY, FAILED, PROCESSING or PAUSED job goes to the back of the line. With
     * `resetAttempts` (a user's Rebuild or Retry) the attempt count and `build_error_code` are cleared
     * in the same transaction. The old generation and `active_generation` stay.
     * Returns false and fills `error` (may be null) when the book is unknown or the transaction fails.
     */
    bool queueRebuild(const QString &bookId, const QString &errorCode, QString *error,
                      bool resetAttempts = false);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

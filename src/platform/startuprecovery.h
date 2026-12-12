#ifndef BERRYREADER_PLATFORM_STARTUPRECOVERY_H
#define BERRYREADER_PLATFORM_STARTUPRECOVERY_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "storagepaths.h"

/** What the startup recovery did (counts, for the log and the self-test). */
struct RecoverySummary {
    RecoverySummary()
        : jobsRequeued(0), jobsFailed(0), jobsCreated(0), stagingRemoved(0), generationsRemoved(0)
        , orphanFoldersRemoved(0), readyRequeued(0), ok(true)
    {
    }

    int jobsRequeued;          ///< Interrupted PROCESSING/PAUSED jobs put back in the queue (attempt + 1).
    int jobsFailed;            ///< Interrupted jobs that reached the attempt limit (FAILED, "interrupted").
    int jobsCreated;           ///< Queued books that had no job row.
    int stagingRemoved;        ///< Folders of `BBIF/.staging` that belong to no live job.
    int generationsRemoved;    ///< Unreferenced generation folders (crash after the rename).
    int orphanFoldersRemoved;  ///< `BBIF/<id>`, `library/<id>` and `covers/<id>` of books that no longer exist.
    int readyRequeued;         ///< READY books whose active generation is missing on disk (queued again).
    bool ok;                   ///< False when the database could not be read or written (see `detail`).
    QString detail;
};

/**
 * The startup recovery of the queue. It replaces the old
 * "mark every QUEUED/PROCESSING book FAILED" and "empty tmp/ blindly":
 *  1. an interrupted job (PROCESSING or PAUSED: pause in place does not survive a restart) goes back to
 *     QUEUED with attempt + 1, or to FAILED ("interrupted") at the limit; the count of
 *     `books.attempt_count` is authoritative and the job row mirrors it (core::planQueueRecovery);
 *  2. a QUEUED, PROCESSING or PAUSED book without a job row gets a job;
 *  3. staging folders under `BBIF/.staging` that belong to no live job are removed (the interrupted job
 *     is rebuilt from scratch and the builder clears its folder anyway);
 *  4. READY books whose active generation is not on disk are put back in the queue (never READY
 *     without a valid generation); only the manifest's existence is checked here (cheap), the full
 *     digest audit runs when a book is opened;
 *  5. generation folders that are neither active nor in a live job are removed (no adoption), and
 *     folders of books that no longer exist are removed ("delete the row first, then the files").
 * Nothing under the user's library folders is touched.
 *
 * Blocking file and SQLite work: runs on the queue worker thread before its first job, never on the UI
 * thread. The connection must belong to the calling thread.
 */
class StartupRecovery
{
public:
    StartupRecovery(const StoragePaths &paths, const QString &connectionName);

    /** @param cancel non-zero stops between steps (may be null) */
    RecoverySummary run(const QAtomicInt *cancel);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

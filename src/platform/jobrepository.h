#ifndef BERRYREADER_PLATFORM_JOBREPOSITORY_H
#define BERRYREADER_PLATFORM_JOBREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "core/bookstate.h"

/** One row of `processing_jobs` (schema v3). Mirrors core::JobRecord without the run token. */
struct JobRow {
    JobRow()
        : jobId(0)
        , state(berryreader::core::kBookQueued)
        , enqueueSeq(0)
        , attemptCount(0)
        , createdAt(0)
        , updatedAt(0)
    {
    }

    qint64 jobId;                     ///< Row id; 0 for a row not yet inserted.
    QString bookId;                   ///< One job per book (UNIQUE).
    berryreader::core::BookState state;
    QString stage;                    ///< Free text stage name for display and logs; may be empty.
    qint64 enqueueSeq;                ///< FIFO key (no priority).
    int attemptCount;                 ///< Failed or interrupted attempts so far.
    QString errorCode;                ///< Stable code of the last failure; empty otherwise.
    QString generation;               ///< Generation being built; empty before the build starts.
    QString sourceSha256;             ///< Hash of the book file the job was queued for.
    qint64 createdAt;                 ///< Unix seconds (UTC).
    qint64 updatedAt;                 ///< Unix seconds (UTC).
};

/**
 * Reads and writes `processing_jobs`. Uses the QtSql connection named at construction, which must
 * belong to the calling thread (see Database). Single-writer rule: only the queue worker's
 * connection writes job rows; the UI and the scanner ask the queue owner to enqueue. Every call is
 * one statement, hence atomic; a multi-step change (activation) wraps its calls in its own
 * transaction. The job token (core/jobtoken) is checked by the caller before each write.
 */
class JobRepository
{
public:
    explicit JobRepository(const QString &connectionName);

    /**
     * Inserts a job. `row.bookId` is required and must not already have a job; `createdAt` and
     * `updatedAt` of 0 mean "now". On success `jobId` receives the new row id (may be null).
     * Returns false and fills `error` on failure (no such book, duplicate job).
     */
    bool insertJob(const JobRow &row, qint64 *jobId, QString *error);

    /** Reads the job of one book. `found` tells whether it exists; false only when the query failed. */
    bool findByBook(const QString &bookId, bool *found, JobRow *row, QString *error);

    /**
     * Reads up to `limit` jobs in FIFO order (state is not a filter; enqueue_seq, then job_id).
     * A job table is bounded by the 5,000 book limit, the caller passes that bound.
     */
    bool listJobs(int limit, QList<JobRow> *rows, QString *error);

    /**
     * The first QUEUED job after the cursor (`afterSeq`, `afterJobId`) in FIFO order, which is
     * `ORDER BY enqueue_seq, job_id`. Start with `afterSeq` -1 and `afterJobId` 0.
     * The worker moves the cursor past a job whose file is unavailable, so that job keeps its place.
     * `found` is false when no further QUEUED job exists; the return is false only when the
     * query failed.
     */
    bool nextQueued(qint64 afterSeq, qint64 afterJobId, bool *found, JobRow *row, QString *error);

    /** Moves a job to a new FIFO position (a rebuild or a retry goes to the back of the line). */
    bool updateEnqueueSeq(qint64 jobId, qint64 enqueueSeq, QString *error);

    /**
     * Ids of the books that are QUEUED, PROCESSING or PAUSED but have no job row (a row written by
     * an older build, or a lost job): startup recovery gives them a job. At most `limit` ids.
     */
    bool listBooksWithoutJob(int limit, QStringList *bookIds, QString *error);

    /**
     * Writes state, stage, attempt count, error code and generation of one job and sets
     * `updated_at`. Returns false when the job does not exist.
     */
    bool updateJob(qint64 jobId, berryreader::core::BookState state, const QString &stage,
                   int attemptCount, const QString &errorCode, const QString &generation,
                   QString *error);

    /** Deletes the job of one book (also removed with the book by ON DELETE CASCADE). */
    bool deleteByBook(const QString &bookId, QString *error);

    /** Number of jobs in `state`, or -1 when the query failed. */
    int countByState(berryreader::core::BookState state, QString *error);

    /**
     * The next FIFO key: the highest `enqueue_seq` plus one (1 for an empty table). Used to restore
     * the queue counter at startup. Returns 0 and fills `error` on failure.
     */
    qint64 nextEnqueueSeq(QString *error);

private:
    QString m_connection;
};

#endif

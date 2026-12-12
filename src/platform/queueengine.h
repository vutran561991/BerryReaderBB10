#ifndef BERRYREADER_PLATFORM_QUEUEENGINE_H
#define BERRYREADER_PLATFORM_QUEUEENGINE_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "bbifbuilder.h"
#include "core/jobdecision.h"
#include "core/jobtoken.h"
#include "jobrepository.h"
#include "storagepaths.h"

/** A job the worker picked, with the token of this run. */
struct QueueJob {
    QueueJob() {}
    JobRow row;                          ///< The `processing_jobs` row as read at the start.
    berryreader::core::JobToken token;   ///< job id + run sequence of this run.
    QString bookId() const { return row.bookId; }
};

/** How one run ended. */
struct JobRunResult {
    JobRunResult() : end(berryreader::core::kRunBuildFailed) {}
    berryreader::core::RunEnd end;
    QString errorCode;     ///< Stable code of a failure (parse or import error name); empty otherwise.
    QString detail;        ///< English technical detail for the log, never book text.
    QString generation;    ///< The generation that became active (kRunCompleted).
};

/**
 * The database and build side of the processing queue, without a thread:
 * ProcessingWorker calls it in a loop. It picks the next job (FIFO by `enqueue_seq`, one job at a time,
 * a job whose file is unavailable is skipped and keeps its place), marks it PROCESSING, runs the
 * ONE build of the app (BbifPreparationService::buildGeneration with JobActivation) and writes the end
 * of the run through core::decideJobFinish.
 *
 * The job state and the book state always change in ONE transaction. `books.attempt_count` and
 * `books.build_error_code` are authoritative; the job row's `attempt_count` is a mirror written in the
 * same transaction. The job token is checked before every write that ends a run.
 *
 * Blocking file, build and SQLite work: never on the UI thread. The connection must belong to the
 * calling thread (the queue worker), which is the only thread that builds.
 */
class QueueEngine
{
public:
    QueueEngine(const StoragePaths &paths, const QString &connectionName);

    /**
     * The first QUEUED job whose book file is available, in FIFO order. `found` is false when none
     * can run now (the queue is empty, or every queued file is unavailable); the return is false only
     * when the database failed. Jobs skipped as unavailable are not changed.
     */
    bool nextRunnable(QueueJob *job, bool *found, QString *error);

    /** QUEUED -> PROCESSING for the job and its book (one transaction); issues the run token. */
    bool markStarted(QueueJob *job, QString *error);

    /** PROCESSING <-> PAUSED for the display state of the running job (one transaction). */
    bool markPaused(const QueueJob &job, bool paused, QString *error);

    /**
     * Builds, validates, commits and activates one generation. Never throws away a book: a failure
     * leaves the previous generation as it was. `sink` pauses in place; `cancel` and the sink's cancel
     * stop the build (the staging folder is removed).
     */
    JobRunResult runBuild(const QueueJob &job, IBbifProgressSink *sink, const QAtomicInt *cancel);

    /**
     * Writes the end of a run (see core::decideJobFinish). `tokenValid` false drops the result (the
     * owner stopped the job because the book is being deleted). A run that completed has already
     * written everything in the activation transaction, so nothing more is written for it.
     */
    bool finish(const QueueJob &job, const JobRunResult &result, bool tokenValid, QString *error);

private:
    StoragePaths m_paths;
    QString m_connection;
    unsigned long m_runSequence;
};

#endif

#include "queueengine.h"

#include <QtCore/QDebug>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include "bbifprep.h"
#include "bookactivity.h"
#include "bookrepository.h"
#include "booksourceresolver.h"
#include "core/availability.h"
#include "core/bookmodel.h"
#include "core/jobqueue.h"
#include "queueactivation.h"

using namespace berryreader::core;

namespace {

/** Starts a transaction and rolls back on scope exit unless commit() succeeded. */
class Transaction
{
public:
    explicit Transaction(const QString &connection)
        : m_db(QSqlDatabase::database(connection, false)), m_open(m_db.transaction()), m_done(false) {}
    ~Transaction()
    {
        if (m_open && !m_done) {
            m_db.rollback();
        }
    }
    bool isOpen() const { return m_open; }
    QString lastError() const { return m_db.lastError().text(); }
    bool commit()
    {
        m_done = true;
        const bool ok = m_db.commit();
        if (!ok) {
            m_db.rollback();   // a failed COMMIT leaves the transaction open: end it
        }
        return ok;
    }

private:
    QSqlDatabase m_db;
    bool m_open;
    bool m_done;
};

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

} // namespace

QueueEngine::QueueEngine(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
    , m_runSequence(0)
{
}

bool QueueEngine::nextRunnable(QueueJob *job, bool *found, QString *error)
{
    *found = false;
    JobRepository jobs(m_connection);
    const BookSourceResolver resolver(m_paths, m_connection);
    qint64 afterSeq = -1;
    qint64 afterJob = 0;
    // Bounded by the queue limit: one job per book, at most 5,000 books.
    for (std::size_t i = 0; i < kMaxQueueJobs; ++i) {
        bool more = false;
        JobRow row;
        if (!jobs.nextQueued(afterSeq, afterJob, &more, &row, error)) {
            return false;
        }
        if (!more) {
            return true;
        }
        const ResolvedSource source = resolver.resolve(row.bookId, 0);
        if (mayStartJob(source.availability) && source.available()) {
            job->row = row;
            *found = true;
            return true;
        }
        afterSeq = row.enqueueSeq;   // unavailable: skipped, keeps its place
        afterJob = row.jobId;
    }
    return true;
}

bool QueueEngine::markStarted(QueueJob *job, QString *error)
{
    BookRepository books(m_connection);
    JobRepository jobs(m_connection);
    bool bookFound = false;
    int attempts = 0;
    QString lastCode;
    if (!books.findAttempts(job->row.bookId, &bookFound, &attempts, &lastCode, error) || !bookFound) {
        setError(error, bookFound ? *error : QString("no such book"));
        return false;
    }
    attempts = clampAttempts(attempts);
    Transaction tx(m_connection);
    if (!tx.isOpen()) {
        setError(error, "cannot start a transaction: " + tx.lastError());
        return false;
    }
    // Books first: a deleted book fails here and the job row is left alone (it is deleted with it).
    if (!books.updateState(job->row.bookId, kBookProcessing, QString(), 0, error) ||
        !jobs.updateJob(job->row.jobId, kBookProcessing, QString::fromLatin1("building"), attempts,
                        QString(), QString(), error)) {
        return false;
    }
    if (!tx.commit()) {
        setError(error, "commit failed: " + tx.lastError());
        return false;
    }
    m_runSequence = nextRunSequence(m_runSequence);
    job->token = JobToken(static_cast<unsigned long>(job->row.jobId), m_runSequence);
    job->row.attemptCount = attempts;
    job->row.state = kBookProcessing;
    return true;
}

bool QueueEngine::markPaused(const QueueJob &job, bool paused, QString *error)
{
    BookRepository books(m_connection);
    JobRepository jobs(m_connection);
    const BookState state = paused ? kBookPaused : kBookProcessing;
    Transaction tx(m_connection);
    if (!tx.isOpen()) {
        setError(error, "cannot start a transaction: " + tx.lastError());
        return false;
    }
    // Only while the job still runs: a job that ended or was deleted meanwhile is left alone.
    JobRow current;
    bool found = false;
    if (!jobs.findByBook(job.row.bookId, &found, &current, error)) {
        return false;
    }
    if (!found || static_cast<unsigned long>(current.jobId) != job.token.jobId ||
        (current.state != kBookProcessing && current.state != kBookPaused)) {
        setError(error, "the job is not running any more");
        return false;
    }
    if (!books.updateState(job.row.bookId, state, QString(), 0, error) ||
        !jobs.updateJob(current.jobId, state, QString::fromLatin1(paused ? "paused" : "building"),
                        current.attemptCount, QString(), QString(), error)) {
        return false;
    }
    if (!tx.commit()) {
        setError(error, "commit failed: " + tx.lastError());
        return false;
    }
    return true;
}

JobRunResult QueueEngine::runBuild(const QueueJob &job, IBbifProgressSink *sink,
                                   const QAtomicInt *cancel)
{
    JobRunResult result;
    const QString bookId = job.row.bookId;
    JobActivation activation(m_paths, m_connection, job.token);
    // A rebuild is refused for the open book, but a job that was queued earlier can still meet an
    // open book (the book was queued as corrupt and opened elsewhere): the sweep then keeps the old
    // generations.
    const BbifPrepOutcome prep = BbifPreparationService(m_paths, m_connection).buildGeneration(
        bookId, cancel, sink, OpenBookRegistry::instance().isOpen(bookId), &activation);
    result.detail = prep.detail;
    if (prep.ready) {
        result.end = kRunCompleted;
        result.generation = prep.generation;
        return result;
    }
    if (prep.status == kImportCancelled) {
        result.end = kRunStopped;
        return result;
    }
    if (prep.error == kImportErrorNoOriginal) {
        result.end = kRunFileUnavailable;
        return result;
    }
    result.end = kRunBuildFailed;
    result.errorCode = prep.parseError != kParseOk
                           ? QString::fromLatin1(parseErrorName(prep.parseError))
                           : QString::fromLatin1(importErrorName(prep.error));
    if (activation.stale()) {
        result.errorCode.clear();   // not the book's fault: finish() drops it (stale token)
        return result;
    }
    // The SD card was pulled or the file deleted while the build ran: the failure is the file's, not the
    // book's. The job goes back to its place without a failed attempt and nothing is deleted;
    // the book is built when its file is back.
    if (BookSourceResolver(m_paths, m_connection).filePath(bookId).isEmpty()) {
        result.end = kRunFileUnavailable;
        result.errorCode.clear();
    }
    return result;
}

bool QueueEngine::finish(const QueueJob &job, const JobRunResult &result, bool tokenValid,
                         QString *error)
{
    BookRepository books(m_connection);
    JobRepository jobs(m_connection);
    JobRow current;
    bool jobFound = false;
    if (!jobs.findByBook(job.row.bookId, &jobFound, &current, error)) {
        return false;
    }
    // After a completed run the activation transaction already wrote READY; the job row is READY.
    const bool stillMine = jobFound && static_cast<unsigned long>(current.jobId) == job.token.jobId &&
                           (current.state == kBookProcessing || current.state == kBookPaused ||
                            (result.end == kRunCompleted && current.state == kBookReady));
    const JobToken now(stillMine ? job.token.jobId : 0, job.token.sequence);
    const bool current_ok = tokenValid &&
        checkToken(stillMine, now, job.token, kTokenUpdate) == kTokenAccepted;

    bool bookFound = false;
    int attempts = 0;
    QString lastCode;
    if (!books.findAttempts(job.row.bookId, &bookFound, &attempts, &lastCode, error)) {
        return false;
    }
    const JobFinish decision = decideJobFinish(result.end, attempts, current_ok && bookFound);
    if (decision.action == kFinishDrop || decision.action == kFinishActivate) {
        return true;
    }

    const bool failedAttempt = decision.action == kFinishRetryLater || decision.action == kFinishFail;
    const QString code = failedAttempt ? result.errorCode : lastCode;
    Transaction tx(m_connection);
    if (!tx.isOpen()) {
        setError(error, "cannot start a transaction: " + tx.lastError());
        return false;
    }
    // FAILED shows its stable code as the book's reason; a requeued book shows none.
    const QString stateError = decision.action == kFinishFail ? result.errorCode : QString();
    if (!books.updateState(job.row.bookId, decision.bookState, stateError, 0, error) ||
        !books.updateAttempts(job.row.bookId, decision.attemptCount, code, error) ||
        !jobs.updateJob(current.jobId, decision.jobState, QString(), decision.attemptCount, code,
                        QString(), error)) {
        return false;
    }
    if (!tx.commit()) {
        setError(error, "commit failed: " + tx.lastError());
        return false;
    }
    qDebug() << "[queue] run ended: action" << int(decision.action) << "attempts"
             << decision.attemptCount << "code" << code;
    return true;
}

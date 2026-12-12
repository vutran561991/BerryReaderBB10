#include "booksearch.h"

#include <QtCore/QDebug>

#include <string>

#include "debuglog.h"
#include "readingsession.h"

namespace core = berryreader::core;

namespace {

/** Longest join in the destructor (app exit only); the worker checks its run id per block. */
const unsigned long kExitJoinTimeoutMs = 2000;

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

BookSearchWorker::BookSearchWorker(const StoragePaths &paths, QObject *parent)
    : QThread(parent)
    , m_paths(paths)
    , m_latest(0)
    , m_hasJob(false)
    , m_quit(false)
    , m_jobRun(0)
{
}

void BookSearchWorker::submit(int run, const QString &bookId, const QString &generation,
                              const core::FoldedText &query)
{
    {
        QMutexLocker lock(&m_mutex);
        m_jobRun = run;
        m_jobBook = bookId;
        m_jobGeneration = generation;
        m_jobQuery = query;
        m_hasJob = true;
    }
    m_wake.wakeOne();
}

void BookSearchWorker::setLatestRun(int run)
{
    m_latest.fetchAndStoreOrdered(run);
}

void BookSearchWorker::shutdown()
{
    m_latest.fetchAndStoreOrdered(-1);  // stops a job in progress at its next block
    {
        QMutexLocker lock(&m_mutex);
        m_quit = true;
    }
    m_wake.wakeOne();
}

bool BookSearchWorker::shouldStop() const
{
    // Only called from run() on the worker thread, while no submit() can happen (the worker is busy).
    return static_cast<int>(m_latest) != m_jobRun;
}

void BookSearchWorker::onResults(const QVariantList &batch)
{
    emit resultsReady(m_jobRun, batch);
}

void BookSearchWorker::run()
{
    for (;;) {
        QString book;
        QString generation;
        core::FoldedText query;
        int run = 0;
        {
            QMutexLocker lock(&m_mutex);
            while (!m_hasJob && !m_quit) {
                m_wake.wait(&m_mutex);
            }
            if (m_quit) {
                return;
            }
            m_hasJob = false;
            run = m_jobRun;
            book = m_jobBook;
            generation = m_jobGeneration;
            query = m_jobQuery;
        }
        const BookSearchSummary summary = runBookSearch(m_paths, book, generation, query, this);
#ifdef BR_DEVTOOLS
        // Numbers only: never the query or the book text.
        qDebug("[search] ended ok=%d results=%d truncated=%d cancelled=%d ms=%d", summary.ok ? 1 : 0,
               summary.count, summary.truncated ? 1 : 0, summary.cancelled ? 1 : 0, summary.elapsedMs);
#endif
        emit searchEnded(run, summary.count, summary.truncated, summary.cancelled, summary.ok);
    }
}

BookSearch::BookSearch(ReadingSession *session, const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_session(session)
    , m_paths(storageRoot)
    , m_worker(0)
    , m_count(0)
    , m_running(false)
    , m_workerCreated(0)
{
    if (m_session) {
        // A closed (or switched) book ends the search: its results would point into a book that
        // is no longer on screen.
        connect(m_session, SIGNAL(activeChanged()), this, SLOT(onSessionActiveChanged()));
    }
}

BookSearch::~BookSearch()
{
    if (!m_worker) {
        return;
    }
    // App exit only: this is the one wait of the class. The worker is told to stop its job and to
    // quit, and ends within a block. If it still does not, the thread object is left alone (a
    // leak at exit is harmless; deleting a running QThread is not). No terminate().
    m_worker->shutdown();
    if (m_worker->wait(kExitJoinTimeoutMs)) {
        delete m_worker;
    } else {
        qWarning("[search] the search worker did not end within %lu ms at exit", kExitJoinTimeoutMs);
    }
    m_worker = 0;
}

void BookSearch::setRunning(bool running)
{
    if (running != m_running) {
        m_running = running;
        emit runningChanged();
    }
}

void BookSearch::invalidate()
{
    BR_ACT(QString("search invalidate run=%1 running=%2 delivered=%3").arg(m_state.current()).arg(m_running).arg(m_count));
    m_state.reject();
    m_count = 0;
    if (m_worker) {
        m_worker->setLatestRun(m_state.current());
    }
    setRunning(false);
}

void BookSearch::submit(const QString &bookId, const QString &generation, const core::FoldedText &query)
{
    const int run = m_state.begin();  // also makes every answer of the previous run stale
    BR_ACT(QString("search accepted run=%1 len=%2").arg(run).arg(static_cast<int>(query.originalLength)));
    m_count = 0;
    m_pendingBook = bookId;
    m_pendingGeneration = generation;
    m_pendingQuery = query;
    if (!m_worker) {
        // One reusable worker for the whole app run; the per-search threads are gone.
        m_worker = new BookSearchWorker(m_paths);
        ++m_workerCreated;
        connect(m_worker, SIGNAL(resultsReady(int, QVariantList)), this,
                SLOT(onResults(int, QVariantList)), Qt::QueuedConnection);
        connect(m_worker, SIGNAL(searchEnded(int, int, bool, bool, bool)), this,
                SLOT(onEnded(int, int, bool, bool, bool)), Qt::QueuedConnection);
        m_worker->start(QThread::LowPriority);
    }
    m_worker->setLatestRun(run);
    setRunning(true);
    pump();
}

void BookSearch::pump()
{
    int run = 0;
    if (m_worker && m_state.takePending(&run)) {
        m_worker->submit(run, m_pendingBook, m_pendingGeneration, m_pendingQuery);
    }
}

void BookSearch::start(const QString &query)
{
    // Every start() is a new intent: a refused one invalidates the previous run as well, so the
    // old results never show next to the new message.
    if (!m_session || !m_session->active() || m_session->bookId().isEmpty() ||
        m_session->generation().isEmpty()) {
        BR_ACT(QString("search rejected reason=noBook len=%1").arg(query.length()));
        invalidate();
        emit failed(QLatin1String("noBook"));
        return;
    }
    core::FoldedText folded;
    const char *reason = 0;
    switch (core::normaliseQuery(utf8(query), &folded)) {
    case core::kQueryOk:
        break;
    case core::kQueryTooShort:
        reason = "tooShort";
        break;
    case core::kQueryTooLong:
        reason = "tooLong";
        break;
    case core::kQueryInvalid:
        reason = "invalid";
        break;
    }
    if (reason) {
        BR_ACT(QString("search rejected reason=%1 len=%2").arg(QLatin1String(reason)).arg(query.length()));
        invalidate();
        emit failed(QLatin1String(reason));
        return;
    }
    submit(m_session->bookId(), m_session->generation(), folded);
}

#ifdef BR_DEVTOOLS
void BookSearch::startForTest(const QString &bookId, const QString &generation,
                              const core::FoldedText &query)
{
    submit(bookId, generation, query);
}
#endif

void BookSearch::cancel()
{
    if (!m_running) {
        return;
    }
    const int delivered = m_count;
    BR_ACT(QString("search cancel run=%1 delivered=%2").arg(m_state.current()).arg(delivered));
    invalidate();
    emit finished(delivered, false, true);
}

void BookSearch::onResults(int run, const QVariantList &results)
{
    if (!m_state.acceptResult(run)) {
        BR_ACT(QString("search drop stale results run=%1 current=%2 n=%3").arg(run).arg(m_state.current()).arg(results.size()));
        return;
    }
    m_count += results.size();
    emit resultsAdded(results);
}

void BookSearch::onEnded(int run, int count, bool truncated, bool cancelled, bool ok)
{
    // The worker is idle again whatever the age of the run; only the current run is reported.
    m_state.workerFinished(run);
    const bool current = m_state.end(run);
    BR_ACT(QString("search end run=%1 current=%2 count=%3 truncated=%4 cancelled=%5 ok=%6")
               .arg(run).arg(current).arg(count).arg(truncated).arg(cancelled).arg(ok));
    if (current) {
        setRunning(false);
        if (!ok) {
            emit failed(QLatin1String("searchFailed"));
        } else {
            emit finished(count, truncated, cancelled);
        }
    }
    pump();  // the newest pending request, if any, runs now
}

void BookSearch::onSessionActiveChanged()
{
    if (m_session && !m_session->active()) {
        cancel();
    }
}

#include "processingworker.h"

#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMutexLocker>

#include "bbifyield.h"
#include "bookactivity.h"
#include "core/jobdecision.h"
#include "database.h"
#include "governedpacer.h"
#include "governorcontrol.h"
#include "queueengine.h"
#include "startuprecovery.h"

using namespace berryreader::core;

namespace {

/** Milliseconds between two progress signals (about 4 per second). */
const int kProgressIntervalMs = 250;

} // namespace

/** Callbacks of the build, run on the worker thread. */
class ProcessingWorker::SinkEvents
{
public:
    virtual ~SinkEvents() {}
    virtual void pausedChanged(bool paused) = 0;
    virtual void progress(int percent) = 0;
};

/**
 * The pause sink of one job. It adds two things to BbifPauseSink: the book's display state follows the
 * pause (PAUSED while the build waits, PROCESSING again after), and progress reaches the UI throttled.
 * One sink per job; a cancelled sink is never reused.
 */
class WorkerSink : public BbifPauseSink
{
public:
    WorkerSink(ProcessingWorker::SinkEvents *events, GovernedPacer *pacer)
        : m_events(events), m_pacer(pacer), m_marked(false)
    {
        m_clock.start();
    }

    /** Requests the pause; the flag lets the build see it without taking the sink's lock. */
    void requestPause()
    {
        m_pauseFlag = 1;
        pause();
    }
    void requestResume()
    {
        m_pauseFlag = 0;
        resume();
    }

    /**
     * The yield point of the build. First the explicit pause (background, "pause all": the book shows
     * PAUSED and keeps its staging), then the resource governor: it makes the build wait between
     * slices to stay under the cap, and for interaction, low memory, low disk and the other pause
     * conditions. A governor wait is silent (no PAUSED state: it is short and automatic). Every wait
     * is bounded and a cancel (delete, shutdown) wakes it (GovernorControl::wake()).
     */
    bool waitIfPaused(const QAtomicInt *cancel)
    {
        for (;;) {
            // An explicit pause is not the governor's wait: close the open slice first, so the pause
            // is not accounted as CPU time (wall-clock mode); the next slice opens after it.
            if (m_pacer && int(m_pauseFlag) != 0) {
                m_pacer->closeSlice();
            }
            if (!explicitPauseStep(cancel)) {
                return false;
            }
            if (!m_pacer) {
                return true;
            }
            const unsigned long ms = m_pacer->yieldPoint();
            if (ms == 0) {
                return true;
            }
            // Cancel is flagged first and the governor woken after: look again after the decision
            // (which read the generation), so a wake-up cannot be missed.
            if ((cancel && int(*cancel) != 0) || isCancelled()) {
                return false;
            }
#ifdef BR_DEVTOOLS
            beginExternalWait();   // the governor's sleep is not "work" in the longest-gap figure
#endif
            m_pacer->sleep(ms);
#ifdef BR_DEVTOOLS
            endExternalWait();
#endif
        }
    }

    void onProgress(const BbifCheckpoint &checkpoint)
    {
        BbifPauseSink::onProgress(checkpoint);
        if (m_clock.elapsed() >= kProgressIntervalMs) {
            m_clock.restart();
            m_events->progress(checkpoint.percent);
        }
    }

private:
    /** The explicit pause and cancel logic; false when the build must stop. */
    bool explicitPauseStep(const QAtomicInt *cancel)
    {
        if (int(m_pauseFlag) != 0 && !m_marked) {
            m_marked = true;
            m_events->pausedChanged(true);
        }
        const bool goOn = BbifPauseSink::waitIfPaused(cancel);
        if (m_marked) {
            m_marked = false;
            m_events->pausedChanged(false);
        }
        return goOn;
    }

    ProcessingWorker::SinkEvents *m_events;
    GovernedPacer *m_pacer;
    bool m_marked;
    QAtomicInt m_pauseFlag;
    QElapsedTimer m_clock;
};

/** Applies the build's callbacks: stores the pause state and forwards progress as signals. */
class WorkerEvents : public ProcessingWorker::SinkEvents
{
public:
    WorkerEvents(ProcessingWorker *owner, QueueEngine *engine)
        : m_owner(owner), m_engine(engine), m_job(0) {}
    void setJob(const QueueJob *job) { m_job = job; }
    void pausedChanged(bool paused)
    {
        if (!m_job) {
            return;
        }
        QString err;
        if (!m_engine->markPaused(*m_job, paused, &err)) {
            qWarning() << "[queue] pause state not stored:" << err;
        }
        emit m_owner->jobPausedChanged(m_job->bookId(), paused);
    }
    void progress(int percent)
    {
        if (m_job) {
            emit m_owner->jobProgress(m_job->bookId(), percent);
        }
    }

private:
    ProcessingWorker *m_owner;
    QueueEngine *m_engine;
    const QueueJob *m_job;
};

ProcessingWorker::ProcessingWorker(const QString &storageRoot, QObject *parent)
    : QThread(parent)
    , m_paths(storageRoot)
    , m_foreground(true)
    , m_pauseAll(false)
    , m_stop(false)
    , m_wakeSeq(1)
    , m_workHint(true)
    , m_sink(0)
    , m_cancel(0)
{
}

ProcessingWorker::~ProcessingWorker()
{
    requestStop();
    wait();
}

void ProcessingWorker::wake()
{
    QMutexLocker lock(&m_mutex);
    ++m_wakeSeq;
    m_workHint = true;
    m_condition.wakeAll();
}

bool ProcessingWorker::pausedLocked() const
{
    return !m_foreground || m_pauseAll;
}

void ProcessingWorker::applyPauseLocked()
{
    if (m_sink) {
        WorkerSink *sink = static_cast<WorkerSink *>(m_sink);
        if (pausedLocked()) {
            sink->requestPause();
        } else {
            sink->requestResume();
        }
    }
    m_condition.wakeAll();
}

void ProcessingWorker::setForeground(bool foreground)
{
    QMutexLocker lock(&m_mutex);
    if (m_foreground != foreground) {
        m_foreground = foreground;
        applyPauseLocked();
    }
    // The governor (build and scan) pauses in the background too.
    GovernorControl::instance().setForeground(foreground);
}

void ProcessingWorker::setPauseAll(bool paused)
{
    QMutexLocker lock(&m_mutex);
    if (m_pauseAll != paused) {
        m_pauseAll = paused;
        applyPauseLocked();
    }
    GovernorControl::instance().setPauseAll(paused);
}

bool ProcessingWorker::isPaused() const
{
    QMutexLocker lock(&m_mutex);
    return pausedLocked();
}

void ProcessingWorker::requestStop()
{
    {
        QMutexLocker lock(&m_mutex);
        m_stop = true;
        m_cancel.fetchAndStoreOrdered(1);
        m_condition.wakeAll();
    }
    // A build that waits for the governor (indefinite pause) wakes and sees the cancel flag.
    GovernorControl::instance().wake();
    // Wakes a build that waits in a pause or runs: it stops at its next yield point.
    ActiveJobRegistry::instance().stopAny(kJobStopShutdown);
}

void ProcessingWorker::run()
{
    Database database("queue");
    QString error;
    if (!database.open(m_paths.databaseFile(), &error)) {
        qWarning() << "[queue] cannot open the database:" << error;
        emit recoveryFinished();
        return;
    }
    QueueEngine engine(m_paths, database.connectionName());
    // The governor of this thread: it paces the build. The disk flag watches the volume
    // that holds the shared BBIF folder.
    GovernedPacer pacer(kPacerQueue);
    pacer.setDiskWatch(m_paths.sharedRoot());
    // The startup recovery runs first; the scan worker starts only after recoveryFinished(), so it
    // never races the sweep of orphan folders.
    StartupRecovery(m_paths, database.connectionName()).run(&m_cancel);
    emit recoveryFinished();

    unsigned startFailures = 0;   // consecutive markStarted failures (backoff)
    for (;;) {
        unsigned long seenWake = 0;
        {
            QMutexLocker lock(&m_mutex);
            while (!m_stop && (pausedLocked() || !m_workHint)) {
                m_condition.wait(&m_mutex);
            }
            if (m_stop) {
                break;
            }
            seenWake = m_wakeSeq;
        }
        QueueJob job;
        bool found = false;
        if (!engine.nextRunnable(&job, &found, &error)) {
            qWarning() << "[queue] cannot read the queue:" << error;
        }
        if (!found) {
            {
                QMutexLocker lock(&m_mutex);
                if (m_wakeSeq == seenWake) {
                    m_workHint = false;   // nothing runnable: sleep until wake()
                }
            }
            emit queueIdle();
            continue;
        }
        // The sink is published BEFORE the job is marked PROCESSING: a delete that sees the book in
        // the PROCESSING state can always find and stop its job. The token is
        // filled in by markStarted; nothing reads it before the build starts.
        WorkerEvents events(this, &engine);
        events.setJob(&job);
        WorkerSink sink(&events, &pacer);
        ActiveJobRegistry::instance().begin(job.bookId(), &sink);
        if (!engine.markStarted(&job, &error)) {
            ActiveJobRegistry::instance().end();
            // The book or its job vanished (deleted meanwhile): look at the queue again at once. A
            // failure that repeats (a database error) backs off, so it never spins or floods the log.
            qWarning() << "[queue] cannot start a job:" << error;
            ++startFailures;
            if (startFailures > 1) {
                const unsigned long waitMs = qMin<unsigned long>(250UL << qMin<unsigned>(startFailures - 2, 5u), 5000UL);
                QMutexLocker lock(&m_mutex);
                if (!m_stop) {
                    m_condition.wait(&m_mutex, waitMs);
                }
            }
            continue;
        }
        startFailures = 0;
        {
            QMutexLocker lock(&m_mutex);
            m_sink = &sink;
            if (pausedLocked()) {
                sink.requestPause();
            }
        }
        emit jobStarted(job.bookId());
        pacer.activate();
        const JobRunResult result = engine.runBuild(job, &sink, &m_cancel);
        pacer.deactivate();
        {
            QMutexLocker lock(&m_mutex);
            m_sink = 0;
        }
        // A build stopped because its book is being deleted writes nothing: the delete flow removes
        // the row and the files (the token is no longer valid).
        const JobStopReason reason = ActiveJobRegistry::instance().stopReason();
        const bool tokenValid = !(result.end == kRunStopped && reason == kJobStopDelete);
        if (!engine.finish(job, result, tokenValid, &error)) {
            qWarning() << "[queue] cannot store the end of a run:" << error;
        }
        ActiveJobRegistry::instance().end();
        emit jobFinished(job.bookId(), static_cast<int>(result.end));
    }
    database.close();
}

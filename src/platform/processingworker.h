#ifndef BERRYREADER_PLATFORM_PROCESSINGWORKER_H
#define BERRYREADER_PLATFORM_PROCESSINGWORKER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QWaitCondition>

#include "storagepaths.h"

class BbifPauseSink;

/**
 * The ONE builder of the app: a single worker thread that runs the BBIF
 * processing queue. Nothing else builds a BBIF generation (the reader opens READY books only).
 *
 * Life cycle of the thread: open its own database connection ("queue"), run the startup recovery
 * (StartupRecovery), then loop: wait until it may run (the app is in the foreground and "pause all" is
 * off, and there may be work), take the next job (QueueEngine::nextRunnable: FIFO, a job whose file is
 * unavailable is skipped without FAILED), run it, write its end in one transaction. Pause is in place:
 * leaving the foreground or "pause all" pauses the running build at its next yield point, which keeps
 * the staging; the same job continues when the pause ends. A stop (the app closes, the book is
 * deleted) cancels the build; a stop from the owner is not a failed attempt.
 *
 * Threading: the setters and wake() may be called from any thread (the UI thread uses them); the
 * signals are queued to the receiver's thread. No Cascades or QML object is touched here. Idle means
 * the thread sleeps on a condition variable: there is no polling timer.
 */
class ProcessingWorker : public QThread
{
    Q_OBJECT

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit ProcessingWorker(const QString &storageRoot, QObject *parent = 0);
    /** Stops the running build (it is queued again, no attempt counted) and waits for the thread. */
    ~ProcessingWorker();

    /** New work may exist (a scan registered books, a rebuild or retry was queued, the SD card is back). */
    void wake();
    /** The app is in the foreground (true) or not (thumbnail, invisible, asleep: false = pause). */
    void setForeground(bool foreground);
    /** The manual "pause all" switch of the library. */
    void setPauseAll(bool paused);
    /** True when the queue is paused now (not in the foreground, or "pause all"). */
    bool isPaused() const;
    /** The app is closing: stop the running build for good and leave the loop. */
    void requestStop();

Q_SIGNALS:
    /** The startup recovery finished (also when it found nothing to do). The scan starts after it. */
    void recoveryFinished();
    /** A book's job started building: its state is now PROCESSING. */
    void jobStarted(const QString &bookId);
    /** Progress of the running job, 0..100, at most about 4 per second. */
    void jobProgress(const QString &bookId, int percent);
    /** The running job paused in place (true) or continued (false): the book shows PAUSED or PROCESSING. */
    void jobPausedChanged(const QString &bookId, bool paused);
    /** A run ended; `runEnd` is a core::RunEnd (READY, retry later, FAILED, stopped, file unavailable). */
    void jobFinished(const QString &bookId, int runEnd);
    /** Nothing can run now (empty queue, or every queued file is unavailable). */
    void queueIdle();

protected:
    void run();

private:
    friend class WorkerSink;
    friend class WorkerEvents;
public:
    /** Callbacks of the running build (worker thread); implemented in processingworker.cpp. */
    class SinkEvents;

private:
    ProcessingWorker(const ProcessingWorker &);
    ProcessingWorker &operator=(const ProcessingWorker &);

    bool pausedLocked() const;
    void applyPauseLocked();

    StoragePaths m_paths;
    mutable QMutex m_mutex;
    QWaitCondition m_condition;
    bool m_foreground;
    bool m_pauseAll;
    bool m_stop;
    unsigned long m_wakeSeq;     ///< Incremented by every wake(); read under the mutex.
    bool m_workHint;             ///< Set by wake(), cleared when a pass found nothing to run.
    BbifPauseSink *m_sink;       ///< The running job's sink (valid only while set, under the mutex).
    QAtomicInt m_cancel;         ///< Shutdown flag the builder reads at its yield points.
};

#endif

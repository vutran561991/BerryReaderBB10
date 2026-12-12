#ifndef BERRYREADER_PLATFORM_NATIVEWORKERPOOL_H
#define BERRYREADER_PLATFORM_NATIVEWORKERPOOL_H

#include <QtCore/QAtomicInt>
#include <QtCore/QByteArray>
#include <QtCore/QMap>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QVariant>
#include <QtCore/QVariantMap>
#include <QtCore/QWaitCondition>

#include "core/renderscheduler.h"

class QObject;
class SessionToken;

/**
 * A unit of work for NativeWorkerPool. The pool owns a job from submit()
 * until it has run or been dropped, and deletes it on the worker thread or the thread that
 * dropped it, so a job must not depend on its destruction thread.
 */
class NativeJob
{
public:
    NativeJob() : m_tag(0), m_visible(false) {}
    virtual ~NativeJob() {}

    /** Runs on the worker thread. */
    virtual void run() = 0;

    /** A non-zero tag is reported through NativeWorkerPool::jobFinished() after the job ran. */
    void setTag(int tag) { m_tag = tag; }
    int tag() const { return m_tag; }

private:
    friend class NativeWorkerPool;
    int m_tag;
    bool m_visible;  ///< Counted in NativeWorkerPool::visiblePending() while queued or running.
};

/**
 * Replacement groups of jobs queued by the native viewport and the engine: a newer job of a
 * group replaces the queued one (the newest style, font or viewport size is all that matters).
 * Preload groups are kPreloadGroupBase + core::PreloadKind.
 */
enum NativeJobGroup {
    kGroupStyle = 1,
    kGroupFont = 2,
    kGroupRelayout = 3,
    kGroupViewport = 4,
    kGroupRepaint = 5,
    kGroupPreview = 6,
    kPreloadGroupBase = 100
};

/**
 * A job that calls one slot of a QObject directly on the worker thread. It carries up to three
 * arguments of the types the engine's slots use: int, QString and QVariantMap. The target must
 * outlive the pool's thread (the owner stops the pool before deleting it).
 */
class SlotCallJob : public NativeJob
{
public:
    SlotCallJob(QObject *target, const char *slot, const QVariant &a0 = QVariant(),
                const QVariant &a1 = QVariant(), const QVariant &a2 = QVariant());
    void run();

private:
    QObject *m_target;
    QByteArray m_slot;
    QVariantList m_args;
};

/**
 * The single background worker of the native reader: one QThread that
 * sleeps on a condition variable (no polling, no timers) and runs the queued jobs one at a
 * time in the order core::RenderScheduler gives: visible input and layout first, speculative
 * preloads only when nothing else waits. One thread only; a second is added only when device
 * profiling shows a need.
 *
 *  - Submitting visible work (priority at or above core::kPrioLayoutVisible) cancels every
 *    queued speculative job at once, and raises visiblePending() so a speculative job that is
 *    already running can stop at its next checkpoint instead of making the page wait.
 *  - A job of a book session that has ended (SessionToken advanced) is dropped instead of run,
 *    unless it was submitted with core::kTaskKeepWhenStale (style, font, viewport and close).
 *  - A job submitted with core::kTaskBarrier (open book / chapter) is never overtaken by later
 *    jobs, so input cannot run before the page it is meant for exists.
 *  - Queue and speculative caps come from the Eco/Balanced profile; a refused job is deleted.
 *
 * Thread safety: every public method may be called from any thread.
 */
class NativeWorkerPool : public QThread
{
    Q_OBJECT

public:
    /** `session` must outlive the pool. */
    explicit NativeWorkerPool(const SessionToken *session, QObject *parent = 0);
    ~NativeWorkerPool();

    /**
     * Queues a job (see class comment for the rules); the pool takes ownership.
     * @param priority a core::TaskPriority
     * @param session  ticket of the book session the job belongs to
     * @param group    non-zero: replaces a queued job of the same group
     * @param flags    core::kTaskKeepWhenStale | core::kTaskBarrier
     * @return the task id, or 0 when the job was refused (it is deleted)
     */
    unsigned long submit(NativeJob *job, int priority, int session, unsigned long group = 0,
                         unsigned flags = 0);

    /** Switches Eco/Balanced; the new caps apply to the next submit(). */
    void setProfile(berryreader::core::PerformanceProfile profile);
    berryreader::core::PerformanceProfile profile() const;
    berryreader::core::ProfileLimits limits() const;

    /** Visible jobs queued or running (a speculative job yields when this is above zero). */
    int visibleCount() const { return m_visible.fetchAndAddOrdered(0); }
    /** True while a visible job is queued or running. */
    bool visiblePending() const { return visibleCount() > 0; }

    /** Jobs waiting (not counting the one running). */
    int queueDepth() const;
    /** True when nothing is queued or running. */
    bool isIdle() const;
    /** Waits until isIdle() or the timeout; @return false on timeout. Not for the UI thread. */
    bool waitForIdle(int timeoutMs);
    /** Jobs that have run to completion since construction. */
    unsigned long jobsRun() const;
    /** Counters of the underlying scheduler. */
    berryreader::core::SchedulerStats schedulerStats() const;

    /** Drops every queued job, lets the running one finish and joins the thread. Idempotent. */
    void stopAndWait();

Q_SIGNALS:
    /** A job with a non-zero tag finished (queued to the receiver's thread). */
    void jobFinished(int tag);

protected:
    void run();

private:
    Q_DISABLE_COPY(NativeWorkerPool)

    /** Deletes the jobs of dropped task ids (mutex held). */
    void discard(const std::vector<unsigned long> &ids);

    const SessionToken *m_session;
    mutable QMutex m_mutex;
    QWaitCondition m_wake;
    QWaitCondition m_idle;
    berryreader::core::RenderScheduler m_scheduler;
    QMap<unsigned long, NativeJob *> m_jobs;
    bool m_quit;
    bool m_running;
    unsigned long m_jobsRun;
    mutable QAtomicInt m_visible;
};

#endif

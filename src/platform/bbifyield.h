#ifndef BERRYREADER_PLATFORM_BBIFYIELD_H
#define BERRYREADER_PLATFORM_BBIFYIELD_H

#include <QtCore/QAtomicInt>
#include <QtCore/QMutex>
#include <QtCore/QWaitCondition>

#ifdef BR_DEVTOOLS
#include <QtCore/QElapsedTimer>
#endif

#include "bbifbuilder.h"
#include "core/pausegate.h"

/**
 * The one yield check of the BBIF builder. True when the build must stop
 * (the cancel flag is set, or the sink was cancelled). While the sink is paused this call
 * blocks (pause in place) and returns false after the resume. Replaces the three private
 * isStopped helpers of the builder files. Runs on the builder thread.
 * @param cancel the caller's cancel flag (may be null)
 * @param sink   the progress/yield hook (may be null: then only the flag counts)
 */
bool bbifStopped(const QAtomicInt *cancel, IBbifProgressSink *sink);

/**
 * An IBbifProgressSink that can pause, resume and cancel one build from another thread. The queue
 * worker and the pause-in-place self-test use it. The pause/resume/cancel rule
 * is core::PauseGate; this class adds the mutex and condition variable and the last checkpoint.
 *
 * Pausing keeps the builder blocked at its next yield point with its staging and open files
 * intact. The wait wakes at once on resume() or cancel(), and every kWakeMs to look at the
 * caller's own cancel flag (an atomic that cannot signal the condition variable); it is a bounded
 * sleep, not a busy loop. Thread-safe: pause/resume/cancel/lastCheckpoint from any thread,
 * waitIfPaused/onProgress from the builder thread.
 */
class BbifPauseSink : public IBbifProgressSink
{
public:
    BbifPauseSink();

    /** Asks the builder to wait at its next yield point. */
    void pause();
    /** Wakes a paused builder. */
    void resume();
    /** Stops the build for good (wakes a paused builder, which then removes its staging). */
    void cancel();

    bool isPaused() const;
    bool isCancelled() const;
    /** Number of pause requests that took effect. */
    unsigned long pauseCount() const;
    /** The latest checkpoint the builder reported (zeroed before the first). */
    BbifCheckpoint lastCheckpoint() const;
    /** True while the builder is blocked inside waitIfPaused (it reached the pause). */
    bool isWaiting() const;

    void onProgress(const BbifCheckpoint &checkpoint);
    bool waitIfPaused(const QAtomicInt *cancel);
    bool stopRequested() const { return isCancelled(); }

#ifdef BR_DEVTOOLS
    /** Longest stretch between two yield points, in microseconds (read after the build ended). */
    long long longestGapUs() const { return m_gaps.longestGapUs(); }
    /** Yield points reached (read after the build ended). */
    unsigned long yieldCount() const { return m_gaps.yieldCount(); }
    /**
     * The builder thread waits for something other than the pause (the resource governor's sleep):
     * that time is not work between two yield points. Builder thread only.
     */
    void beginExternalWait();
    void endExternalWait();
#endif

    /** Interval at which a paused builder looks at the caller's cancel flag. */
    static const unsigned long kWakeMs = 250;

private:
    BbifPauseSink(const BbifPauseSink &);
    BbifPauseSink &operator=(const BbifPauseSink &);

    mutable QMutex m_mutex;
    QWaitCondition m_wake;
    berryreader::core::PauseGate m_gate;
    BbifCheckpoint m_last;
    bool m_waiting;
    /** 0 while nothing can block or stop the builder (lock-free fast path), 1 otherwise. */
    QAtomicInt m_attention;
#ifdef BR_DEVTOOLS
    berryreader::core::YieldGapTracker m_gaps;   ///< Touched by the builder thread only.
    QElapsedTimer m_clock;
#endif
};

#endif

#ifndef BERRYREADER_CORE_PAUSEGATE_H
#define BERRYREADER_CORE_PAUSEGATE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Pause in place: the decision logic of a builder yield point. A yield point
// asks the gate what to do: carry on, wait (the worker is paused and keeps its staging) or stop
// (cancel: delete, shutdown). The platform wraps this state in a mutex and a condition variable
// and blocks while poll() says "wait"; keeping the rule here makes the ordering host-testable.

namespace berryreader {
namespace core {

/** What a yield point must do. */
enum YieldAction {
    kYieldContinue,   ///< Not paused: go on.
    kYieldWait,       ///< Paused: block (keeping staging) until resume or cancel.
    kYieldCancel      ///< Cancelled: stop and clean up.
};

/**
 * The pause/resume/cancel state of one build. Cancel is final and wins over pause: a paused build
 * that is cancelled wakes up and stops, and a resume after a cancel changes nothing. Not
 * thread-safe by itself (the platform locks around it).
 */
class PauseGate
{
public:
    PauseGate();

    /** Asks the worker to wait at its next yield point. No effect after cancel(). */
    void requestPause();
    /** Lets a paused worker go on. No effect when it was not paused or after cancel(). */
    void resume();
    /** Stops the build for good (also wakes a paused worker). */
    void cancel();

    /** The action for a worker that reached a yield point now. */
    YieldAction poll() const;

    bool isPaused() const { return m_paused && !m_cancelled; }
    bool isCancelled() const { return m_cancelled; }
    /** How many pause requests took effect (a repeated request while paused counts once). */
    unsigned long pauseCount() const { return m_pauseCount; }

private:
    bool m_paused;
    bool m_cancelled;
    unsigned long m_pauseCount;
};

/**
 * Measures the gap between consecutive yield points, excluding time spent waiting while paused.
 * The longest gap is the longest stretch of work that could not be interrupted, which is
 * logged in developer builds. Times are microseconds from any monotonic clock.
 */
class YieldGapTracker
{
public:
    YieldGapTracker();

    /** Forgets everything; the next yield point only starts the measurement. */
    void reset();
    /** A yield point was reached at `nowUs` and the worker goes on at once. */
    void onYield(long long nowUs);
    /** A yield point was reached and the worker starts waiting (closes the running gap). */
    void onWaitBegin(long long nowUs);
    /** The wait ended at `nowUs`; the next gap starts here. */
    void onWaitEnd(long long nowUs);

    /** The longest gap seen so far, in microseconds (0 before two yield points). */
    long long longestGapUs() const { return m_longestUs; }
    /** Number of yield points seen. */
    unsigned long yieldCount() const { return m_count; }

private:
    void closeGap(long long nowUs);

    bool m_running;
    long long m_startUs;
    long long m_longestUs;
    unsigned long m_count;
};

} // namespace core
} // namespace berryreader

#endif

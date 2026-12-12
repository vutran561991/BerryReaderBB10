#ifndef BERRYREADER_PLATFORM_GOVERNEDPACER_H
#define BERRYREADER_PLATFORM_GOVERNEDPACER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/resourcegovernor.h"
#include "scanthrottle.h"
#include "threadclock.h"

/** Which governed thread a pacer paces (also the slot of its debug numbers). */
enum PacerSlot {
    kPacerQueue = 0,   ///< The BBIF queue worker.
    kPacerScan = 1     ///< The library scan and SHA-256 hashing (library operations thread).
};

/**
 * Paces ONE worker thread with the resource governor. It owns a
 * ThreadCpuClock and a core::ResourceGovernor and reads the shared inputs from GovernorControl.
 * It must only be used by the thread it paces (the CPU clock is the calling thread's).
 *
 * Use: the worker calls activate() when it starts a stretch of work, then asks at its yield points.
 * yieldPoint() / sliceBoundary() return how many milliseconds the worker must wait before it goes
 * on (0 = go on); the worker waits with sleep() (a bounded condition-variable wait, woken at once
 * when an input changes, never a busy loop) and asks again. A wait is never longer than kIdlePollMs
 * (kPollMs while a hold is active), so
 * the caller can look at its own cancel flags between waits; whoever sets a cancel flag also calls
 * GovernorControl::wake(), so a long indefinite wait ends at once.
 *
 *  - yieldPoint(): for a builder that reaches a yield point very often. It is cheap (an atomic read
 *    and, every few calls, a clock read) and ends a slice only after the planned CPU length.
 *  - sliceBoundary(): for work that already comes in slices (about 1 MiB hashed, a batch of
 *    files): every call ends the slice.
 * A section that cannot be sliced (libmobi, one image decode) simply makes the slice longer; the
 * governor counts the excess after the fact and lengthens the next sleep (overshoot, never hidden).
 *
 * The free space of `diskPath` (if set) is read about every 5 s here, on the worker thread, and
 * reported as the low-disk flag.
 */
class GovernedPacer
{
public:
    /**
     * Longest single wait in ms while the wait can end without a change being reported (a finite
     * sleep, or a scroll or page-turn hold that expires by itself).
     */
    static const unsigned long kPollMs = 100;
    /**
     * Longest single wait in ms during an indefinite pause with no hold active: every end of such a
     * pause bumps the control's generation or calls GovernorControl::wake(), so the thread need not
     * wake 10 times a second. The wait stays bounded as a safety net.
     */
    static const unsigned long kIdlePollMs = 1000;

    explicit GovernedPacer(int slot);

    /** Folder whose volume's free space feeds the low-disk flag (empty = no check). */
    void setDiskWatch(const QString &path);
    /** The thread starts working: the budget is shared with the other active threads. */
    void activate();
    /** The thread stops working (idle or finished): publishes the last numbers and gives its share back. */
    void deactivate();
    bool active() const { return m_active; }
    /**
     * Ends the running slice now (no-op when none runs). Call before a wait that the governor does
     * not decide (an explicit pause), so the wait is not accounted as the slice's CPU time.
     */
    void closeSlice();

    unsigned long yieldPoint();
    unsigned long sliceBoundary();
    /**
     * Waits `ms` (bounded by the limit decide() chose: kPollMs or kIdlePollMs) on the control's
     * condition variable. Returns at once when an input changed since the last decision, and when
     * GovernorControl::wake() is called (cancel, shutdown).
     */
    void sleep(unsigned long ms);

    /** The CPU clock mode, for the debug export. */
    const ThreadCpuClock &clock() const { return m_clock; }

private:
    unsigned long decide();
    void startSlice();
    void checkDisk();
    void publish();

    int m_slot;
    ThreadCpuClock m_clock;
    berryreader::core::ResourceGovernor m_governor;
    bool m_active;
    bool m_open;                       ///< A slice is running.
    int m_seenGeneration;
    unsigned long m_waitLimitMs;       ///< Longest wait chosen by the last decision.
    unsigned m_calls;
    unsigned long long m_sliceStartCpu;
    unsigned long long m_lastDiskCheck;
    QString m_diskPath;
    unsigned long m_slices;
    unsigned long long m_longestSlice;
};

/**
 * The scan's and the hasher's pacing hook (IScanThrottle) backed by a GovernedPacer. beginWork()
 * and endWork() are called by LibraryOpsWorker on the scan thread; afterSlice() blocks while the
 * governor says wait and returns false only when the cancel flag was set.
 */
class GovernedScanThrottle : public IScanThrottle
{
public:
    /** @param watchPath folder whose volume's free space feeds the low-disk flag */
    explicit GovernedScanThrottle(const QString &watchPath);

    void beginWork(const QAtomicInt *cancel);
    void endWork();
    bool afterSlice();

private:
    GovernedPacer m_pacer;
    const QAtomicInt *m_cancel;
};

#endif

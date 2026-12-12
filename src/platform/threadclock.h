#ifndef BERRYREADER_PLATFORM_THREADCLOCK_H
#define BERRYREADER_PLATFORM_THREADCLOCK_H

#include "core/resourcegovernor.h"

/**
 * The real core::IClock of the resource governor. Wall time is
 * CLOCK_MONOTONIC. CPU time is the CPU clock of the CALLING thread: clock_gettime(
 * CLOCK_THREAD_CPUTIME_ID), so one instance must only be read by the thread it measures.
 *
 * Spike S4 (accuracy and granularity of that clock on QNX 6.6) has no device result yet. So the
 * clock is conservative in two ways [UNVERIFIED, GUESS]: if the thread CPU clock cannot be read
 * when the object is made, it falls back at once to the wall-time approximation; and the fallback
 * can be chosen on purpose with kWallApprox (or the build flag BR_GOVERNOR_WALL_CLOCK). In the
 * approximation a slice's "CPU time" is its wall time, which is never smaller than the real CPU
 * time, so the governor sleeps longer and the duty cycle stays at or under the cap (the cost is a
 * slower queue, and time spent blocked on I/O is charged as CPU). The mode is disclosed in the
 * debug export.
 */
class ThreadCpuClock : public berryreader::core::IClock
{
public:
    enum Mode {
        kThreadCpu,    ///< CLOCK_THREAD_CPUTIME_ID.
        kWallApprox    ///< Timed slices: CPU time is taken as wall time.
    };

    /** Probes the thread CPU clock; `forceWallApprox` (or BR_GOVERNOR_WALL_CLOCK) selects the fallback. */
    explicit ThreadCpuClock(bool forceWallApprox = false);

    Mode mode() const { return m_mode; }
    /** Selects the mode by hand, before the clock is first used (the two clocks have different origins). */
    void setMode(Mode mode) { m_mode = mode; }

    unsigned long long wallMicros();
    unsigned long long threadCpuMicros();

private:
    Mode m_mode;
    unsigned long long m_last;   ///< Last thread CPU reading, returned if a later read fails.
};

#endif

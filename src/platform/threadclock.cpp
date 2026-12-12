#include "threadclock.h"

#include <time.h>

namespace {

unsigned long long toMicros(const struct timespec &ts)
{
    return static_cast<unsigned long long>(ts.tv_sec) * 1000000ULL +
           static_cast<unsigned long long>(ts.tv_nsec) / 1000ULL;
}

} // namespace

ThreadCpuClock::ThreadCpuClock(bool forceWallApprox)
    : m_mode(kThreadCpu), m_last(0)
{
    struct timespec ts;
#ifdef BR_GOVERNOR_WALL_CLOCK
    forceWallApprox = true;
#endif
    if (forceWallApprox || clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) {
        m_mode = kWallApprox;
    }
}

unsigned long long ThreadCpuClock::wallMicros()
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return toMicros(ts);
}

unsigned long long ThreadCpuClock::threadCpuMicros()
{
    if (m_mode == kWallApprox) {
        return wallMicros();
    }
    struct timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) {
        // A read that fails later counts as no CPU used (the last value); the mode is not switched
        // in mid-run, because the two clocks have different origins.
        return m_last;
    }
    m_last = toMicros(ts);
    return m_last;
}

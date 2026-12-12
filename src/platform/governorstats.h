#ifndef BERRYREADER_PLATFORM_GOVERNORSTATS_H
#define BERRYREADER_PLATFORM_GOVERNORSTATS_H

// Numbers the governed threads publish for the BR_DEVTOOLS debug export. The whole
// file is empty in a release build: the governor itself ships, its export does not.
#ifdef BR_DEVTOOLS

#include <QtCore/QMutex>

/** One governed thread's latest numbers (all microseconds unless named). Numbers only. */
struct GovernorSample {
    GovernorSample()
        : valid(false), threadCpuMicros(0), publishWallMicros(0), context(0), pauseReason(0),
          capPercent(0), slices(0), overshootCount(0), overshootLastMicros(0),
          overshootMaxMicros(0), longestSliceMicros(0), wallApprox(false) {}

    bool valid;
    unsigned long long threadCpuMicros;    ///< Raw CPU clock of the thread at the time of publishing.
    unsigned long long publishWallMicros;  ///< Monotonic wall time of that moment.
    int context;                           ///< A core::GovernorContext.
    int pauseReason;                       ///< A core::PauseReason.
    int capPercent;                        ///< Effective cap, percent of one core (0 while paused).
    unsigned long slices;
    unsigned long overshootCount;
    unsigned long long overshootLastMicros;
    unsigned long long overshootMaxMicros;
    unsigned long long longestSliceMicros;
    bool wallApprox;                       ///< The CPU clock is the wall-time approximation.
};

/** Two slots, one per governed thread; written by the thread, read by the debug export (UI thread). */
class GovernorStats
{
public:
    enum Slot { kQueue = 0, kScan = 1, kSlots = 2 };

    static GovernorStats &instance();
    void publish(int slot, const GovernorSample &sample);
    bool read(int slot, GovernorSample *out) const;

private:
    GovernorStats() {}
    mutable QMutex m_mutex;
    GovernorSample m_samples[kSlots];
};

#endif // BR_DEVTOOLS

#endif

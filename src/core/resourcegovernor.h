#ifndef BERRYREADER_CORE_RESOURCEGOVERNOR_H
#define BERRYREADER_CORE_RESOURCEGOVERNOR_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The resource governor of the processing queue. The budget is a percent of ONE
// core (thread CPU time / monotonic wall time). Active caps are combined by MIN; any pause condition
// wins; an idle grace period and battery margins stop flapping. The governor never sleeps itself: it
// answers "how long to sleep before the next slice", and the platform waits on a condition variable
// for that long (no busy wait). Time comes from an IClock, so tests use a fake clock.

#include <cstddef>

#include "renderscheduler.h"

namespace berryreader {
namespace core {

/** Source of time for the governor (microseconds). The real one uses the thread CPU clock. */
class IClock
{
public:
    virtual ~IClock() {}
    /** Monotonic wall time. */
    virtual unsigned long long wallMicros() = 0;
    /** CPU time used by the calling thread. */
    virtual unsigned long long threadCpuMicros() = 0;
};

/**
 * The two profiles of `reader.performanceProfile`: the existing core::PerformanceProfile
 * (kProfileBalanced, kProfileEco) of the render scheduler, shared on purpose (one
 * profile for the reader and the queue).
 */
typedef PerformanceProfile GovernorProfile;

/** What the user is doing, which sets the context cap. */
enum GovernorContext {
    kContextLibraryIdle,     ///< Library shown, nothing else.
    kContextStaticReading,   ///< Reading, no scrolling or page turn.
    kContextSettings         ///< A settings page is open.
};

/** Why the queue is paused. Reported in the order of this list when several apply. */
enum PauseReason {
    kPauseNone,
    kPauseAll,            ///< "Pause all" (manual).
    kPauseBackground,     ///< App not in the foreground.
    kPauseBatteryCritical,///< Battery below 10% and not charging.
    kPauseLowMemory,
    kPauseLowDisk,
    kPauseBookOpening,
    kPausePageTurn,
    kPauseScrolling,
    kPauseIdleGrace       ///< Interaction or background just ended; waiting out the grace period.
};

/** Everything the governor needs to know, set by the platform. */
struct GovernorInputs {
    GovernorInputs()
        : profile(kProfileBalanced), context(kContextLibraryIdle), batteryPercent(-1),
          charging(false), scrolling(false), pageTurn(false), bookOpening(false),
          background(false), lowMemory(false), lowDisk(false), pauseAll(false), shareCount(1) {}

    GovernorProfile profile;
    GovernorContext context;
    int batteryPercent;   ///< 0..100; -1 = unknown (no battery rule is applied or changed).
    bool charging;
    bool scrolling;
    bool pageTurn;
    bool bookOpening;
    bool background;
    bool lowMemory;
    bool lowDisk;
    bool pauseAll;
    /**
     * Governed threads that run at the same time (queue build and library scan). Each one gets
     * 1/shareCount of the cap, so together they stay inside the one-core budget. 1 = alone; values
     * below 1 count as 1.
     */
    int shareCount;
};

/** Returned by sleepBeforeNextSliceMs() while paused with no known end: wait for update(). */
const unsigned long kSleepIndefinite = static_cast<unsigned long>(-1);

/** Battery thresholds (percent) and the margin before a rule is released. */
const int kBatteryLowPercent = 20;
const int kBatteryCriticalPercent = 10;
const int kBatteryMarginPercent = 3;

/** Default idle grace period (default, tuned on the Passport). */
const unsigned long kDefaultIdleGraceMs = 500;
/** Planned CPU length of one slice (microseconds); more than this is counted as overshoot. */
const unsigned long kDefaultSliceMicros = 10000;
/** Shortest gap between two slices (ms): no busy wait whatever the input. */
const unsigned long kMinSleepMs = 1;

/** The context cap in percent of one core: Library idle 25/8, static reading 12/5, Settings 8/5. */
int contextCapPercent(GovernorProfile profile, GovernorContext context);
/** The cap while the battery is below 20% and not charging: 8 (Balanced), 3 (Eco). */
int batteryCapPercent(GovernorProfile profile);

/** The governor. One instance per queue worker; not thread safe (the owner serialises calls). */
class ResourceGovernor
{
public:
    /** `clock` must outlive the governor. */
    explicit ResourceGovernor(IClock *clock);

    /** Idle grace period before work resumes after interaction or a foreground return. */
    void setIdleGraceMs(unsigned long ms);
    /** Planned slice length in microseconds (at least 1). */
    void setSliceMicros(unsigned long micros);
    unsigned long sliceMicros() const;
    /**
     * Upper bound of the CPU time one slice may be accounted (microseconds; 0 = no bound). A safety
     * net for the wall-clock approximation, where a slice that spanned a wait would otherwise record
     * a huge "CPU" time and make the next sleep very long.
     */
    void setMaxSliceCpuMicros(unsigned long long micros);

    /** Stores new inputs; tracks battery hysteresis and starts the grace period when needed. */
    void update(const GovernorInputs &inputs);

    /** The reason to pause now (kPauseNone when work may run). Reads the clock for the grace period. */
    PauseReason pauseReason();
    bool isPaused();
    /** MIN of the active caps in percent of one core, divided by shareCount (at least 1%); 0 while paused. */
    int effectiveCapPercent();

    /** Marks the start of a work slice. */
    void beginSlice();
    /** Marks its end: accounts CPU and wall time and any overshoot. */
    void endSlice();

    /**
     * How long to wait before the next slice may start, in ms (rounded up; 0 = start now). While
     * paused: the rest of the grace period, or kSleepIndefinite. After a slice that used `cpu`, the
     * period since its start is cpu * 100 / cap, so a section that ran long (libmobi, an image decode)
     * lengthens this sleep; at least kMinSleepMs separates two slices.
     */
    unsigned long sleepBeforeNextSliceMs();

    /** CPU time of the last slice (microseconds). */
    unsigned long long lastSliceCpuMicros() const;
    /** Slices that ran longer than sliceMicros(), the last and the largest excess (microseconds). */
    unsigned long overshootCount() const;
    unsigned long long lastOvershootMicros() const;
    unsigned long long maxOvershootMicros() const;
    /** Total CPU time of all slices (microseconds). */
    unsigned long long totalCpuMicros() const;
    /** Measured duty over first slice start to last slice end, in 1/1000 of one core (0 before 2 ms). */
    unsigned long measuredDutyPermille() const;

private:
    int activeCapPercent() const;

    IClock *m_clock;
    GovernorInputs m_inputs;
    unsigned long m_graceMs;
    unsigned long m_sliceMicros;
    unsigned long long m_maxSliceCpu;
    bool m_batteryLow;
    bool m_batteryCritical;
    unsigned long long m_graceUntil;
    bool m_sliceOpen;
    unsigned long long m_sliceStartWall;
    unsigned long long m_sliceStartCpu;
    bool m_haveSlice;
    unsigned long long m_lastStartWall;
    unsigned long long m_lastEndWall;
    unsigned long long m_lastCpu;
    unsigned long long m_firstStartWall;
    unsigned long long m_totalCpu;
    unsigned long m_overshootCount;
    unsigned long long m_lastOvershoot;
    unsigned long long m_maxOvershoot;
};

} // namespace core
} // namespace berryreader

#endif

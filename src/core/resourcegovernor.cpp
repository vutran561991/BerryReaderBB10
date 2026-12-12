#include "resourcegovernor.h"

namespace berryreader {
namespace core {

namespace {

const unsigned long long kMaxU64 = static_cast<unsigned long long>(-1);

unsigned long long saturatingAdd(unsigned long long a, unsigned long long b)
{
    return (a > kMaxU64 - b) ? kMaxU64 : a + b;
}

/** Microseconds to whole ms, rounded up, below kSleepIndefinite. */
unsigned long ceilMs(unsigned long long micros)
{
    const unsigned long long ms = micros / 1000 + ((micros % 1000) != 0 ? 1 : 0);
    return ms >= kSleepIndefinite ? kSleepIndefinite - 1 : static_cast<unsigned long>(ms);
}

bool isInteraction(const GovernorInputs &in)
{
    return in.scrolling || in.pageTurn || in.bookOpening || in.background;
}

} // namespace

int contextCapPercent(GovernorProfile profile, GovernorContext context)
{
    const bool eco = (profile == kProfileEco);
    switch (context) {
    case kContextLibraryIdle: return eco ? 8 : 25;
    case kContextStaticReading: return eco ? 5 : 12;
    case kContextSettings: return eco ? 5 : 8;
    }
    return eco ? 5 : 8;  // unknown context: the lowest cap of its profile
}

int batteryCapPercent(GovernorProfile profile)
{
    return profile == kProfileEco ? 3 : 8;
}

ResourceGovernor::ResourceGovernor(IClock *clock)
    : m_clock(clock), m_graceMs(kDefaultIdleGraceMs), m_sliceMicros(kDefaultSliceMicros),
      m_maxSliceCpu(0), m_batteryLow(false), m_batteryCritical(false), m_graceUntil(0), m_sliceOpen(false),
      m_sliceStartWall(0), m_sliceStartCpu(0), m_haveSlice(false), m_lastStartWall(0),
      m_lastEndWall(0), m_lastCpu(0), m_firstStartWall(0), m_totalCpu(0), m_overshootCount(0),
      m_lastOvershoot(0), m_maxOvershoot(0)
{
}

void ResourceGovernor::setIdleGraceMs(unsigned long ms)
{
    m_graceMs = ms;
}

void ResourceGovernor::setSliceMicros(unsigned long micros)
{
    m_sliceMicros = micros == 0 ? 1 : micros;
}

unsigned long ResourceGovernor::sliceMicros() const
{
    return m_sliceMicros;
}

void ResourceGovernor::setMaxSliceCpuMicros(unsigned long long micros)
{
    m_maxSliceCpu = micros;
}

void ResourceGovernor::update(const GovernorInputs &inputs)
{
    GovernorInputs next = inputs;
    if (next.batteryPercent > 100) {
        next.batteryPercent = 100;
    }
    // The grace period starts when an interaction or the background state ends.
    if (isInteraction(m_inputs) && !isInteraction(next)) {
        m_graceUntil = saturatingAdd(m_clock->wallMicros(),
                                     static_cast<unsigned long long>(m_graceMs) * 1000);
    }
    // Battery rules enter below their threshold and leave only with a margin; charging clears both;
    // an unknown level (-1) changes nothing.
    if (next.charging) {
        m_batteryLow = false;
        m_batteryCritical = false;
    } else if (next.batteryPercent >= 0) {
        const int level = next.batteryPercent;
        if (m_batteryCritical) {
            m_batteryCritical = level < kBatteryCriticalPercent + kBatteryMarginPercent;
        } else {
            m_batteryCritical = level < kBatteryCriticalPercent;
        }
        if (m_batteryLow) {
            m_batteryLow = level < kBatteryLowPercent + kBatteryMarginPercent;
        } else {
            m_batteryLow = level < kBatteryLowPercent;
        }
    }
    m_inputs = next;
}

PauseReason ResourceGovernor::pauseReason()
{
    if (m_inputs.pauseAll) return kPauseAll;
    if (m_inputs.background) return kPauseBackground;
    if (m_batteryCritical) return kPauseBatteryCritical;
    if (m_inputs.lowMemory) return kPauseLowMemory;
    if (m_inputs.lowDisk) return kPauseLowDisk;
    if (m_inputs.bookOpening) return kPauseBookOpening;
    if (m_inputs.pageTurn) return kPausePageTurn;
    if (m_inputs.scrolling) return kPauseScrolling;
    if (m_clock->wallMicros() < m_graceUntil) return kPauseIdleGrace;
    return kPauseNone;
}

bool ResourceGovernor::isPaused()
{
    return pauseReason() != kPauseNone;
}

int ResourceGovernor::effectiveCapPercent()
{
    return isPaused() ? 0 : activeCapPercent();
}

int ResourceGovernor::activeCapPercent() const
{
    int cap = contextCapPercent(m_inputs.profile, m_inputs.context);
    if (m_batteryLow) {
        const int battery = batteryCapPercent(m_inputs.profile);
        cap = battery < cap ? battery : cap;
    }
    // Threads that work together split the one-core budget (never below 1%, so none starves).
    if (m_inputs.shareCount > 1) {
        cap /= m_inputs.shareCount;
        if (cap < 1) {
            cap = 1;
        }
    }
    return cap;
}

void ResourceGovernor::beginSlice()
{
    m_sliceStartWall = m_clock->wallMicros();
    m_sliceStartCpu = m_clock->threadCpuMicros();
    m_sliceOpen = true;
}

void ResourceGovernor::endSlice()
{
    if (!m_sliceOpen) {
        return;
    }
    m_sliceOpen = false;
    const unsigned long long wall = m_clock->wallMicros();
    const unsigned long long cpuNow = m_clock->threadCpuMicros();
    // A clock that steps back (or a fake that was reset) counts as zero, never as a huge value.
    unsigned long long cpu = cpuNow >= m_sliceStartCpu ? cpuNow - m_sliceStartCpu : 0;
    if (m_maxSliceCpu > 0 && cpu > m_maxSliceCpu) {
        cpu = m_maxSliceCpu;
    }
    if (!m_haveSlice) {
        m_firstStartWall = m_sliceStartWall;
    }
    m_haveSlice = true;
    m_lastStartWall = m_sliceStartWall;
    m_lastEndWall = wall >= m_sliceStartWall ? wall : m_sliceStartWall;
    m_lastCpu = cpu;
    m_totalCpu = saturatingAdd(m_totalCpu, cpu);
    // A section that cannot be sliced (libmobi, one image decode) runs past the planned slice. It is
    // accounted here, after the fact: the sleep computed from `cpu` is longer, and the excess is
    // kept for the debug export. It is never hidden.
    m_lastOvershoot = cpu > m_sliceMicros ? cpu - m_sliceMicros : 0;
    if (m_lastOvershoot > 0) {
        ++m_overshootCount;
        if (m_lastOvershoot > m_maxOvershoot) {
            m_maxOvershoot = m_lastOvershoot;
        }
    }
}

unsigned long ResourceGovernor::sleepBeforeNextSliceMs()
{
    const unsigned long long now = m_clock->wallMicros();
    const PauseReason reason = pauseReason();
    if (reason == kPauseIdleGrace) {
        const unsigned long long later = m_clock->wallMicros();
        return later < m_graceUntil ? ceilMs(m_graceUntil - later) : kMinSleepMs;
    }
    if (reason != kPauseNone) {
        return kSleepIndefinite;
    }
    if (!m_haveSlice) {
        return 0;
    }
    const int cap = activeCapPercent();  // never 0: the pause was ruled out above
    // Period since the slice start that keeps the average at `cap` percent of one core. Computed with
    // the current cap, so a lower cap lengthens a sleep already in progress.
    unsigned long long period = (m_lastCpu > kMaxU64 / 100 ? kMaxU64 / 100 : m_lastCpu) * 100 /
                                static_cast<unsigned long long>(cap);
    unsigned long long nextAt = saturatingAdd(m_lastStartWall, period);
    const unsigned long long minAt =
        saturatingAdd(m_lastEndWall, static_cast<unsigned long long>(kMinSleepMs) * 1000);
    if (nextAt < minAt) {
        nextAt = minAt;
    }
    return now >= nextAt ? 0 : ceilMs(nextAt - now);
}

unsigned long long ResourceGovernor::lastSliceCpuMicros() const
{
    return m_lastCpu;
}

unsigned long ResourceGovernor::overshootCount() const
{
    return m_overshootCount;
}

unsigned long long ResourceGovernor::lastOvershootMicros() const
{
    return m_lastOvershoot;
}

unsigned long long ResourceGovernor::maxOvershootMicros() const
{
    return m_maxOvershoot;
}

unsigned long long ResourceGovernor::totalCpuMicros() const
{
    return m_totalCpu;
}

unsigned long ResourceGovernor::measuredDutyPermille() const
{
    if (!m_haveSlice || m_lastEndWall <= m_firstStartWall) {
        return 0;
    }
    const unsigned long long span = m_lastEndWall - m_firstStartWall;
    if (span < 2000) {
        return 0;
    }
    const unsigned long long cpu = m_totalCpu > kMaxU64 / 1000 ? kMaxU64 / 1000 : m_totalCpu;
    return static_cast<unsigned long>(cpu * 1000 / span);
}

} // namespace core
} // namespace berryreader

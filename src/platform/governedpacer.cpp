#include "governedpacer.h"

#include <QtCore/QDir>
#include <QtCore/QFile>

#include <sys/statvfs.h>

#include "governorcontrol.h"
#ifdef BR_DEVTOOLS
#include "governorstats.h"
#endif

namespace core = berryreader::core;

namespace {

/** The clock is read every this many yield points (a power of two) when nothing changed. */
const unsigned kClockEveryCalls = 8;
/** Free space is read at most this often (microseconds): 5 s. */
const unsigned long long kDiskCheckEveryMicros = 5ULL * 1000000ULL;

/** Free bytes for a non-privileged process on the volume holding `path`, or -1. */
long long freeBytesAt(const QString &path)
{
    struct statvfs info;
    if (statvfs(QFile::encodeName(path).constData(), &info) != 0) {
        return -1;
    }
    return static_cast<long long>(info.f_bavail) * static_cast<long long>(info.f_frsize);
}

/** `path` or its nearest existing parent folder (the BBIF folder may not be created yet). */
QString existingFolder(const QString &path)
{
    QDir dir(path);
    while (!dir.exists() && dir.cdUp()) {
    }
    return dir.path();
}

} // namespace

const unsigned long GovernedPacer::kPollMs;
const unsigned long GovernedPacer::kIdlePollMs;

GovernedPacer::GovernedPacer(int slot)
    : m_slot(slot)
    , m_governor(&m_clock)
    , m_active(false)
    , m_open(false)
    , m_seenGeneration(0)
    , m_waitLimitMs(kPollMs)
    , m_calls(0)
    , m_sliceStartCpu(0)
    , m_lastDiskCheck(0)
    , m_slices(0)
    , m_longestSlice(0)
{
    // In the wall-clock approximation a slice that spans a wait would be accounted as CPU time.
    // The pacer closes slices around the waits it knows of; this bound is the safety net for the rest.
    if (m_clock.mode() == ThreadCpuClock::kWallApprox) {
        m_governor.setMaxSliceCpuMicros(4ULL * m_governor.sliceMicros());
    }
}

void GovernedPacer::setDiskWatch(const QString &path)
{
    m_diskPath = path;
}

void GovernedPacer::activate()
{
    if (m_active) {
        return;
    }
    m_active = true;
    GovernorControl::instance().workerActive(true);
    // The budget starts counting here, not at the first yield point.
    m_governor.update(GovernorControl::instance().snapshot());
    startSlice();
}

void GovernedPacer::deactivate()
{
    if (!m_active) {
        return;
    }
    if (m_open) {
        m_governor.endSlice();
        m_open = false;
    }
    publish();
    m_active = false;
    GovernorControl::instance().workerActive(false);
}

void GovernedPacer::startSlice()
{
    m_governor.beginSlice();
    m_sliceStartCpu = m_clock.threadCpuMicros();
    m_open = true;
}

unsigned long GovernedPacer::yieldPoint()
{
    if (m_active && m_open) {
        // Fast path: no input changed and the slice is still short. Most calls end here.
        if (GovernorControl::instance().generation() == m_seenGeneration) {
            if ((++m_calls & (kClockEveryCalls - 1)) != 0) {
                return 0;
            }
            const unsigned long long cpu = m_clock.threadCpuMicros();
            if (cpu < m_sliceStartCpu || cpu - m_sliceStartCpu < m_governor.sliceMicros()) {
                return 0;
            }
        }
    }
    return decide();
}

unsigned long GovernedPacer::sliceBoundary()
{
    return decide();
}

void GovernedPacer::closeSlice()
{
    if (!m_open) {
        return;
    }
    m_governor.endSlice();
    m_open = false;
    ++m_slices;
    if (m_governor.lastSliceCpuMicros() > m_longestSlice) {
        m_longestSlice = m_governor.lastSliceCpuMicros();
    }
}

unsigned long GovernedPacer::decide()
{
    closeSlice();
    GovernorControl &control = GovernorControl::instance();
    // Read BEFORE the snapshot: a change after this point makes sleep() return at once.
    m_seenGeneration = control.generation();
    checkDisk();
    const core::GovernorInputs inputs = control.snapshot();
    m_governor.update(inputs);
    const unsigned long ms = m_governor.sleepBeforeNextSliceMs();
    publish();
    if (ms == 0) {
        startSlice();
        return 0;
    }
    // Wait in bounded steps; the caller asks again after each. An indefinite pause ends only with a
    // reported change (generation bump or wake()), so it waits long, unless a scroll or page-turn
    // hold is active: a hold expires by itself, without any report.
    if (ms == core::kSleepIndefinite) {
        m_waitLimitMs = (inputs.scrolling || inputs.pageTurn) ? kPollMs : kIdlePollMs;
        return m_waitLimitMs;
    }
    m_waitLimitMs = kPollMs;
    return ms > kPollMs ? kPollMs : ms;
}

void GovernedPacer::sleep(unsigned long ms)
{
    GovernorControl::instance().waitMs(ms > m_waitLimitMs ? m_waitLimitMs : ms, m_seenGeneration);
}

void GovernedPacer::checkDisk()
{
    if (m_diskPath.isEmpty()) {
        return;
    }
    const unsigned long long now = m_clock.wallMicros();
    if (now == 0) {
        return;   // the wall clock could not be read: keep the last known disk state (no underflow below)
    }
    if (m_lastDiskCheck != 0 && now >= m_lastDiskCheck && now - m_lastDiskCheck < kDiskCheckEveryMicros) {
        return;
    }
    m_lastDiskCheck = now;
    GovernorControl::instance().reportFreeBytes(freeBytesAt(existingFolder(m_diskPath)));
}

void GovernedPacer::publish()
{
#ifdef BR_DEVTOOLS
    GovernorSample sample;
    sample.threadCpuMicros = m_clock.threadCpuMicros();
    sample.publishWallMicros = m_clock.wallMicros();
    sample.context = static_cast<int>(GovernorControl::instance().snapshot().context);
    sample.pauseReason = static_cast<int>(m_governor.pauseReason());
    sample.capPercent = m_governor.effectiveCapPercent();
    sample.slices = m_slices;
    sample.overshootCount = m_governor.overshootCount();
    sample.overshootLastMicros = m_governor.lastOvershootMicros();
    sample.overshootMaxMicros = m_governor.maxOvershootMicros();
    sample.longestSliceMicros = m_longestSlice;
    sample.wallApprox = m_clock.mode() == ThreadCpuClock::kWallApprox;
    GovernorStats::instance().publish(m_slot, sample);
#endif
}

GovernedScanThrottle::GovernedScanThrottle(const QString &watchPath)
    : m_pacer(kPacerScan)
    , m_cancel(0)
{
    m_pacer.setDiskWatch(watchPath);
}

void GovernedScanThrottle::beginWork(const QAtomicInt *cancel)
{
    m_cancel = cancel;
    m_pacer.activate();
}

void GovernedScanThrottle::endWork()
{
    m_pacer.deactivate();
    m_cancel = 0;
}

bool GovernedScanThrottle::afterSlice()
{
    if (!m_pacer.active()) {
        m_pacer.activate();   // a caller that did not announce its work is still paced
    }
    for (;;) {
        if (m_cancel && int(*m_cancel) != 0) {
            return false;
        }
        const unsigned long ms = m_pacer.sliceBoundary();
        if (ms == 0) {
            return true;
        }
        // The cancel flag is set before GovernorControl::wake(): looking again after the decision
        // (which read the generation) closes the window in which the wake-up could be missed.
        if (m_cancel && int(*m_cancel) != 0) {
            return false;
        }
        m_pacer.sleep(ms);
    }
}

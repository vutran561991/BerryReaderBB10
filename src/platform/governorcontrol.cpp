#include "governorcontrol.h"

#include <QtCore/QMutexLocker>

#include <time.h>

namespace core = berryreader::core;

GovernorControl::GovernorControl()
    : m_workers(0)
    , m_generation(0)
{
}

GovernorControl &GovernorControl::instance()
{
    static GovernorControl control;
    return control;
}

unsigned long long GovernorControl::nowMicros()
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return static_cast<unsigned long long>(ts.tv_sec) * 1000000ULL +
           static_cast<unsigned long long>(ts.tv_nsec) / 1000ULL;
}

void GovernorControl::changedLocked()
{
    m_generation.fetchAndAddOrdered(1);
    m_condition.wakeAll();
}

void GovernorControl::setProfile(const QString &name)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setProfile(core::profileFromText(name.toLatin1().constData()));
    changedLocked();
}

void GovernorControl::setTopPage(const QString &objectName)
{
    if (objectName.isEmpty()) {
        return;   // a dialog or sheet took the top (or the shell closes): keep the previous context
    }
    QMutexLocker lock(&m_mutex);
    m_feed.setTopPage(objectName.toUtf8().constData());
    changedLocked();
}

void GovernorControl::setForeground(bool foreground)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setBackground(!foreground);
    changedLocked();
}

void GovernorControl::setPauseAll(bool paused)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setPauseAll(paused);
    changedLocked();
}

void GovernorControl::setBookOpening(bool opening)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setBookOpening(opening);
    changedLocked();
}

void GovernorControl::setLowMemory(bool low)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setLowMemory(low);
    changedLocked();
}

void GovernorControl::setBattery(int percent, bool charging)
{
    QMutexLocker lock(&m_mutex);
    m_feed.setBattery(percent, charging);
    changedLocked();
}

void GovernorControl::noteScroll()
{
    const unsigned long long now = nowMicros();
    QMutexLocker lock(&m_mutex);
    // Only the start of a scroll is news for the workers (they pause); the hold is just extended.
    const bool wasScrolling = m_feed.snapshot(now, 1).scrolling;
    m_feed.noteScroll(now);
    if (!wasScrolling) {
        changedLocked();
    }
}

void GovernorControl::notePageTurn()
{
    const unsigned long long now = nowMicros();
    QMutexLocker lock(&m_mutex);
    const bool was = m_feed.snapshot(now, 1).pageTurn;
    m_feed.notePageTurn(now);
    if (!was) {
        changedLocked();
    }
}

core::GovernorInputs GovernorControl::snapshot() const
{
    const unsigned long long now = nowMicros();
    QMutexLocker lock(&m_mutex);
    return m_feed.snapshot(now, m_workers);
}

void GovernorControl::reportFreeBytes(long long freeBytes)
{
    QMutexLocker lock(&m_mutex);
    const bool was = m_feed.lowDisk();
    const bool now = core::lowDiskNext(freeBytes, was);
    if (now != was) {
        m_feed.setLowDisk(now);
        changedLocked();
    }
}

void GovernorControl::workerActive(bool active)
{
    QMutexLocker lock(&m_mutex);
    if (active) {
        ++m_workers;
    } else if (m_workers > 0) {
        --m_workers;
    }
    changedLocked();
}

void GovernorControl::wake()
{
    QMutexLocker lock(&m_mutex);
    changedLocked();
}

void GovernorControl::waitMs(unsigned long ms, int seenGeneration)
{
    QMutexLocker lock(&m_mutex);
    // Every bump happens under this mutex, so a change between the worker's snapshot and this wait
    // is seen here and the wait is skipped (no lost wake-up).
    if (int(m_generation) != seenGeneration) {
        return;
    }
    m_condition.wait(&m_mutex, ms);
}

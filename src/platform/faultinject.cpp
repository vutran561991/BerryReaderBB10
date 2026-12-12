// The fault injector. Debug builds only (BR_DEVTOOLS); not in the release sources.
#include "faultinject.h"

#include <QtCore/QDebug>
#include <QtCore/QMutexLocker>

#include <unistd.h>

using namespace berryreader::core;

namespace {

/** Exit code of a kill-mode fault, the same value as the durable-commit self-test. */
const int kKillExit = 86;

} // namespace

FaultInjector::FaultInjector()
    : m_mode(kFaultModeStop)
    , m_crashed(false)
{
}

FaultInjector &FaultInjector::instance()
{
    static FaultInjector injector;
    return injector;
}

void FaultInjector::arm(FaultPoint point, FaultMode mode, int skip)
{
    QMutexLocker lock(&m_mutex);
    m_trigger.arm(point, skip);
    m_mode = mode;
    m_crashed = false;
}

void FaultInjector::reset()
{
    QMutexLocker lock(&m_mutex);
    m_trigger.reset();
    m_mode = kFaultModeStop;
    m_crashed = false;
}

bool FaultInjector::hit(FaultPoint point)
{
    {
        QMutexLocker lock(&m_mutex);
        if (!m_trigger.hit(point)) {
            return false;
        }
        if (m_mode == kFaultModeStop) {
            m_crashed = faultPointIsCrash(point);
            qWarning() << "[fault] injected stop at" << faultPointName(point);
            return true;
        }
    }
    // Kill mode: like a kill, no destructor, no flush. The mutex is released first.
    qWarning() << "[fault] ending the process at" << faultPointName(point) << "exit" << kKillExit;
    ::_exit(kKillExit);
    return true;
}

bool FaultInjector::crashed() const
{
    QMutexLocker lock(&m_mutex);
    return m_crashed;
}

bool FaultInjector::fired() const
{
    QMutexLocker lock(&m_mutex);
    return m_trigger.fired();
}

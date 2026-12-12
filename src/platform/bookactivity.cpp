#include "bookactivity.h"

#include <QtCore/QMutexLocker>

#include "bbifyield.h"
#include "governorcontrol.h"

OpenBookRegistry::OpenBookRegistry()
{
}

OpenBookRegistry &OpenBookRegistry::instance()
{
    static OpenBookRegistry registry;
    return registry;
}

void OpenBookRegistry::set(const QString &bookId)
{
    QMutexLocker lock(&m_mutex);
    m_bookId = bookId;
}

void OpenBookRegistry::clear()
{
    QMutexLocker lock(&m_mutex);
    m_bookId.clear();
}

QString OpenBookRegistry::current() const
{
    QMutexLocker lock(&m_mutex);
    return m_bookId;
}

bool OpenBookRegistry::isOpen(const QString &bookId) const
{
    QMutexLocker lock(&m_mutex);
    return !bookId.isEmpty() && m_bookId == bookId;
}

ActiveJobRegistry::ActiveJobRegistry()
    : m_sink(0)
    , m_reason(kJobStopNone)
{
}

ActiveJobRegistry &ActiveJobRegistry::instance()
{
    static ActiveJobRegistry registry;
    return registry;
}

void ActiveJobRegistry::begin(const QString &bookId, BbifPauseSink *sink)
{
    QMutexLocker lock(&m_mutex);
    m_bookId = bookId;
    m_sink = sink;
    m_reason = kJobStopNone;
}

void ActiveJobRegistry::end()
{
    QMutexLocker lock(&m_mutex);
    m_bookId.clear();
    m_sink = 0;
    m_ended.wakeAll();
}

bool ActiveJobRegistry::isRunning(const QString &bookId) const
{
    QMutexLocker lock(&m_mutex);
    return !bookId.isEmpty() && m_bookId == bookId;
}

JobStopReason ActiveJobRegistry::stopReason() const
{
    QMutexLocker lock(&m_mutex);
    return m_reason;
}

bool ActiveJobRegistry::stopAndWait(const QString &bookId, JobStopReason reason, int timeoutMs)
{
    QMutexLocker lock(&m_mutex);
    if (bookId.isEmpty() || m_bookId != bookId) {
        return true;
    }
    // A delete wins over a shutdown reason that was set earlier: the result must be dropped.
    if (m_reason != kJobStopDelete) {
        m_reason = reason;
    }
    if (m_sink) {
        m_sink->cancel();   // the sink stays valid until end(), which needs this lock
        GovernorControl::instance().wake();   // the build may wait for the governor, not the sink
    }
    // The wait ends on end() or after `timeoutMs` in total (a spurious wake-up re-checks).
    const unsigned long step = 100;
    int waited = 0;
    while (m_bookId == bookId && waited < timeoutMs) {
        m_ended.wait(&m_mutex, step);
        waited += static_cast<int>(step);
    }
    return m_bookId != bookId;
}

void ActiveJobRegistry::stopAny(JobStopReason reason)
{
    QMutexLocker lock(&m_mutex);
    if (m_bookId.isEmpty()) {
        return;
    }
    if (m_reason != kJobStopDelete) {
        m_reason = reason;
    }
    if (m_sink) {
        m_sink->cancel();
        GovernorControl::instance().wake();
    }
}

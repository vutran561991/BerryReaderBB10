#include "nativeworkerpool.h"

#include <QtCore/QMetaObject>
#include <QtCore/QMutexLocker>
#include <QtCore/QObject>

#include "sessiontoken.h"

namespace core = berryreader::core;

SlotCallJob::SlotCallJob(QObject *target, const char *slot, const QVariant &a0,
                         const QVariant &a1, const QVariant &a2)
    : m_target(target)
    , m_slot(slot)
{
    if (a0.isValid()) {
        m_args.append(a0);
        if (a1.isValid()) {
            m_args.append(a1);
            if (a2.isValid()) {
                m_args.append(a2);
            }
        }
    }
}

void SlotCallJob::run()
{
    if (!m_target) {
        return;
    }
    // QMetaObject::invokeMethod needs the argument values to stay alive during the call.
    QGenericArgument generic[3];
    int ints[3] = {0, 0, 0};
    QString strings[3];
    QVariantMap maps[3];
    for (int i = 0; i < m_args.size() && i < 3; ++i) {
        const QVariant &value = m_args.at(i);
        switch (value.type()) {
        case QVariant::Int:
            ints[i] = value.toInt();
            generic[i] = QGenericArgument("int", &ints[i]);
            break;
        case QVariant::String:
            strings[i] = value.toString();
            generic[i] = QGenericArgument("QString", &strings[i]);
            break;
        case QVariant::Map:
            maps[i] = value.toMap();
            generic[i] = QGenericArgument("QVariantMap", &maps[i]);
            break;
        default:
            return;  // an argument type the engine slots do not use: nothing safe to call
        }
    }
    // Direct: the slot runs right here on the worker thread, which is the point of the pool.
    QMetaObject::invokeMethod(m_target, m_slot.constData(), Qt::DirectConnection,
                              generic[0], generic[1], generic[2]);
}

NativeWorkerPool::NativeWorkerPool(const SessionToken *session, QObject *parent)
    : QThread(parent)
    , m_session(session)
    , m_quit(false)
    , m_running(false)
    , m_jobsRun(0)
    , m_visible(0)
{
}

NativeWorkerPool::~NativeWorkerPool()
{
    stopAndWait();
}

void NativeWorkerPool::discard(const std::vector<unsigned long> &ids)
{
    for (std::size_t i = 0; i < ids.size(); ++i) {
        NativeJob *job = m_jobs.take(ids[i]);
        if (!job) {
            continue;
        }
        if (job->m_visible) {
            m_visible.fetchAndAddOrdered(-1);
        }
        delete job;
    }
}

unsigned long NativeWorkerPool::submit(NativeJob *job, int priority, int session,
                                       unsigned long group, unsigned flags)
{
    if (!job) {
        return 0;
    }
    QMutexLocker lock(&m_mutex);
    if (m_quit) {
        delete job;
        return 0;
    }
    std::vector<unsigned long> dropped;
    const bool visible = !core::isSpeculativePriority(priority);
    if (visible) {
        // Whatever was being prepared for the old position is not worth finishing now.
        m_scheduler.cancelSpeculative(&dropped);
    }
    const unsigned long id = m_scheduler.push(priority, session, group, flags, &dropped);
    discard(dropped);
    if (id == 0) {
        delete job;
        return 0;
    }
    job->m_visible = visible;
    if (visible) {
        m_visible.fetchAndAddOrdered(1);
    }
    m_jobs.insert(id, job);
    m_wake.wakeOne();
    return id;
}

void NativeWorkerPool::setProfile(core::PerformanceProfile profile)
{
    QMutexLocker lock(&m_mutex);
    m_scheduler.setProfile(profile);
}

core::PerformanceProfile NativeWorkerPool::profile() const
{
    QMutexLocker lock(&m_mutex);
    return m_scheduler.profile();
}

core::ProfileLimits NativeWorkerPool::limits() const
{
    QMutexLocker lock(&m_mutex);
    return m_scheduler.limits();
}

int NativeWorkerPool::queueDepth() const
{
    QMutexLocker lock(&m_mutex);
    return static_cast<int>(m_scheduler.size());
}

bool NativeWorkerPool::isIdle() const
{
    QMutexLocker lock(&m_mutex);
    return m_scheduler.size() == 0 && !m_running;
}

bool NativeWorkerPool::waitForIdle(int timeoutMs)
{
    QMutexLocker lock(&m_mutex);
    while (m_scheduler.size() != 0 || m_running) {
        if (!m_idle.wait(&m_mutex, static_cast<unsigned long>(timeoutMs > 0 ? timeoutMs : 1))) {
            return false;
        }
    }
    return true;
}

unsigned long NativeWorkerPool::jobsRun() const
{
    QMutexLocker lock(&m_mutex);
    return m_jobsRun;
}

core::SchedulerStats NativeWorkerPool::schedulerStats() const
{
    QMutexLocker lock(&m_mutex);
    return m_scheduler.stats();
}

void NativeWorkerPool::stopAndWait()
{
    {
        QMutexLocker lock(&m_mutex);
        m_quit = true;
        std::vector<unsigned long> dropped;
        m_scheduler.clear(&dropped);
        discard(dropped);
        m_wake.wakeAll();
    }
    if (isRunning() && QThread::currentThread() != this) {
        wait();
    }
}

void NativeWorkerPool::run()
{
    m_mutex.lock();
    for (;;) {
        std::vector<unsigned long> dropped;
        core::SchedulerTask task;
        const int session = m_session ? m_session->current() : 0;
        const bool got = m_scheduler.pop(session, &task, &dropped);
        discard(dropped);
        if (!got) {
            m_idle.wakeAll();
            if (m_quit) {
                break;
            }
            // Sleeps until submit() or stopAndWait(): no timer and no polling.
            m_wake.wait(&m_mutex);
            continue;
        }
        NativeJob *job = m_jobs.take(task.id);
        if (!job) {
            continue;
        }
        m_running = true;
        m_mutex.unlock();
        job->run();
        const int tag = job->tag();
        m_mutex.lock();
        m_running = false;
        ++m_jobsRun;
        if (job->m_visible) {
            m_visible.fetchAndAddOrdered(-1);
        }
        delete job;
        if (tag != 0) {
            // Queued to the receiver's thread (the UI thread).
            emit jobFinished(tag);
        }
    }
    m_mutex.unlock();
}

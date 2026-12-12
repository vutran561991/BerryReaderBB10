// Device spikes S4 (thread CPU clock) and S6 (QThread priority mapping on QNX).
// Debug builds only (BR_DEVTOOLS), throwaway.

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QThread>
#include <QtCore/QVector>

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "selftestspikes_cases.h"
#include "selftestspikes_common.h"

using namespace spike;

namespace {

long long ns(const struct timespec &ts)
{
    return static_cast<long long>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

/** Spins until `us` microseconds of wall time have passed (checks the clock every 512 rounds). */
unsigned long busyFor(long long us)
{
    const long long end = monoUs() + us;
    volatile unsigned long sink = 1;
    unsigned long rounds = 0;
    for (;;) {
        for (int i = 0; i < 512; ++i) {
            sink = sink * 2654435761UL + 12345UL;
        }
        ++rounds;
        if (monoUs() >= end) {
            return rounds;
        }
    }
}

void logClockRes(Log *log, const char *name, clockid_t id)
{
    struct timespec ts;
    const int rc = clock_getres(id, &ts);
    log->add(QString("clock_getres(%1) %2 sec=%3 nsec=%4").arg(name, rcText(rc)).arg(static_cast<long long>(ts.tv_sec))
        .arg(static_cast<long long>(ts.tv_nsec)));
}

class S4Case : public SelfTestCase
{
public:
    QString id() const { return "spike-s4"; }
    QString englishName() const { return "Spike S4: thread CPU clock vs wall time"; }
    QString title() const { return "Spike S4: thread CPU clock"; }
    QString hint() const
    {
        return "Busy slices of 10, 50 and 200 ms compared with the CPU clock of the thread; clock resolution and granularity.";
    }
    int timeoutMs() const { return 30000; }

    SelfTestOutcome execute()
    {
        Log log("S4");
        log.add("API: clock_gettime(CLOCK_THREAD_CPUTIME_ID), clock_getres, pthread_getcpuclockid; busy loop checked against CLOCK_MONOTONIC");
        logClockRes(&log, "CLOCK_MONOTONIC", CLOCK_MONOTONIC);
        logClockRes(&log, "CLOCK_REALTIME", CLOCK_REALTIME);
        logClockRes(&log, "CLOCK_THREAD_CPUTIME_ID", CLOCK_THREAD_CPUTIME_ID);
        logClockRes(&log, "CLOCK_PROCESS_CPUTIME_ID", CLOCK_PROCESS_CPUTIME_ID);

        struct timespec ts;
        clockid_t cid = 0;
        int rc = pthread_getcpuclockid(pthread_self(), &cid);
        log.add(QString("pthread_getcpuclockid(self) rc=%1 clockid=%2").arg(rc).arg(static_cast<long>(cid)));
        if (rc == 0) {
            rc = clock_gettime(cid, &ts);
            log.add(QString("clock_gettime(thread clockid) %1 ns=%2").arg(rcText(rc)).arg(ns(ts)));
        }
        rc = clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
        log.add(QString("clock_gettime(CLOCK_THREAD_CPUTIME_ID) %1").arg(rcText(rc)));
        if (rc != 0) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "thread CPU clock unavailable: " + log.summary());
        }

        // Granularity: how often the clock value changes in a tight read loop (bounded: 200000 reads or 100 ms).
        long long prev = 0;
        long long minStep = -1, maxStep = 0;
        int changes = 0;
        const long long stop = monoUs() + 100000;
        long long last = -1;
        for (int i = 0; i < 200000 && monoUs() < stop; ++i) {
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
            const long long now = ns(ts);
            if (last >= 0 && now != last) {
                const long long step = now - last;
                if (minStep < 0 || step < minStep) {
                    minStep = step;
                }
                if (step > maxStep) {
                    maxStep = step;
                }
                ++changes;
            }
            last = now;
            prev = now;
        }
        log.add(QString("granularity: value changes=%1 min_step_ns=%2 max_step_ns=%3 last_ns=%4")
            .arg(changes).arg(minStep).arg(maxStep).arg(prev));

        const int slices[] = { 10, 50, 200 };
        for (int s = 0; s < 3; ++s) {
            for (int rep = 0; rep < 5; ++rep) {
                struct timespec c0, c1;
                clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0);
                const long long w0 = monoUs();
                busyFor(slices[s] * 1000LL);
                const long long w1 = monoUs();
                clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1);
                const long long wall = w1 - w0;
                const long long cpu = (ns(c1) - ns(c0)) / 1000;
                log.add(QString("busy slice=%1ms rep=%2 wall_us=%3 cpu_us=%4 cpu_over_wall=%5").arg(slices[s]).arg(rep + 1)
                    .arg(wall).arg(cpu).arg(wall > 0 ? static_cast<double>(cpu) / wall : 0.0, 0, 'f', 4));
            }
        }
        // A sleeping thread must accumulate (almost) no CPU time.
        struct timespec s0, s1;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &s0);
        const long long sw0 = monoUs();
        usleep(50000);
        const long long sw1 = monoUs();
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &s1);
        log.add(QString("sleep 50ms: wall_us=%1 cpu_us=%2").arg(sw1 - sw0).arg((ns(s1) - ns(s0)) / 1000));
        return manual(log);
    }
};

// --- S6 -------------------------------------------------------------------------------------

const QEvent::Type kPingType = static_cast<QEvent::Type>(QEvent::User + 61);

class PingEvent : public QEvent
{
public:
    explicit PingEvent(long long postedUs) : QEvent(kPingType), posted(postedUs) {}
    long long posted;
};

/** Lives on the UI thread; records how long a posted event waits before the UI event loop delivers it. */
class UiPinger : public QObject
{
public:
    bool event(QEvent *e)
    {
        if (e->type() == kPingType) {
            QMutexLocker lock(&m_lock);
            m_latencies.append(monoUs() - static_cast<PingEvent *>(e)->posted);
            return true;
        }
        return QObject::event(e);
    }
    void reset()
    {
        QMutexLocker lock(&m_lock);
        m_latencies.clear();
    }
    QVector<long long> latencies()
    {
        QMutexLocker lock(&m_lock);
        return m_latencies;
    }

private:
    QMutex m_lock;
    QVector<long long> m_latencies;
};

/** A spinning thread that logs its own scheduling policy and priority. */
class BusyThread : public QThread
{
public:
    BusyThread(Log *log, const QString &label, long long runUs)
        : rounds(0), m_log(log), m_label(label), m_runUs(runUs) {}
    void run()
    {
        int policy = 0;
        struct sched_param param;
        memset(&param, 0, sizeof(param));
        const int rc = pthread_getschedparam(pthread_self(), &policy, &param);
        m_log->add(QString("%1 thread: pthread_getschedparam rc=%2 policy=%3 sched_priority=%4 min=%5 max=%6")
            .arg(m_label).arg(rc).arg(policy).arg(param.sched_priority).arg(sched_get_priority_min(policy))
            .arg(sched_get_priority_max(policy)));
        rounds = busyFor(m_runUs);
    }
    unsigned long rounds;

private:
    Log *m_log;
    QString m_label;
    long long m_runUs;
};

QString priorityName(QThread::Priority p)
{
    switch (p) {
    case QThread::IdlePriority: return "Idle";
    case QThread::LowestPriority: return "Lowest";
    case QThread::LowPriority: return "Low";
    case QThread::NormalPriority: return "Normal";
    case QThread::HighPriority: return "High";
    default: return "Other";
    }
}

class S6Case : public SelfTestCase
{
public:
    S6Case() : m_uiThread(pthread_self()), m_pinger(new UiPinger) {}
    ~S6Case() { delete m_pinger; }
    QString id() const { return "spike-s6"; }
    QString englishName() const { return "Spike S6: QThread priority mapping on QNX"; }
    QString title() const { return "Spike S6: thread priority"; }
    QString hint() const
    {
        return "Runs two spinning threads at Idle, Low and Normal priority and logs the QNX priorities and the UI event latency. Scroll this page during the last 16 s.";
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        Log log("S6");
        log.add("API: QThread::start(Priority), pthread_getschedparam, sched_get_priority_min/max; UI event latency via QCoreApplication::postEvent");
        logSelf(&log, "ui thread", m_uiThread);
        logSelf(&log, "test (pool) thread", pthread_self());
        log.add(QString("QThread::idealThreadCount=%1").arg(QThread::idealThreadCount()));

        runPhase(&log, "no load", QThread::InheritPriority, 0, 1500000);
        runPhase(&log, "2 busy Idle", QThread::IdlePriority, 2, 1500000);
        runPhase(&log, "2 busy Low", QThread::LowPriority, 2, 1500000);
        runPhase(&log, "2 busy Normal", QThread::NormalPriority, 2, 1500000);
        log.add("manual phases: scroll this page now and note how it feels (the log cannot record it)");
        runPhase(&log, "MANUAL 2 busy Low (8 s)", QThread::LowPriority, 2, 8000000);
        runPhase(&log, "MANUAL 2 busy Normal (8 s)", QThread::NormalPriority, 2, 8000000);
        return manual(log);
    }

private:
    static void logSelf(Log *log, const char *name, pthread_t thread)
    {
        int policy = 0;
        struct sched_param param;
        memset(&param, 0, sizeof(param));
        const int rc = pthread_getschedparam(thread, &policy, &param);
        log->add(QString("%1: pthread_getschedparam rc=%2 policy=%3 sched_priority=%4").arg(name).arg(rc).arg(policy)
            .arg(param.sched_priority));
    }

    /** Spawns `threads` spinners at `priority` for `runUs`, posts a ping every 50 ms, logs the latencies. */
    void runPhase(Log *log, const QString &name, QThread::Priority priority, int threads, long long runUs)
    {
        m_pinger->reset();
        BusyThread *busy[2] = { 0, 0 };
        for (int i = 0; i < threads && i < 2; ++i) {
            busy[i] = new BusyThread(log, QString("%1 #%2").arg(name).arg(i + 1), runUs);
            busy[i]->start(priority);
            log->add(QString("%1 #%2: QThread::priority()=%3 after start").arg(name).arg(i + 1)
                .arg(priorityName(busy[i]->priority())));
        }
        const long long end = monoUs() + runUs;
        int posted = 0;
        while (monoUs() < end && posted < 400) {
            QCoreApplication::postEvent(m_pinger, new PingEvent(monoUs()));
            ++posted;
            usleep(50000);
        }
        for (int i = 0; i < 2; ++i) {
            if (busy[i]) {
                busy[i]->wait(20000);
            }
        }
        usleep(100000);   // let the last pings arrive
        const QVector<long long> lat = m_pinger->latencies();
        long long max = 0, sum = 0;
        for (int i = 0; i < lat.size(); ++i) {
            sum += lat.at(i);
            if (lat.at(i) > max) {
                max = lat.at(i);
            }
        }
        QString rounds;
        for (int i = 0; i < 2; ++i) {
            if (busy[i]) {
                rounds += QString(" rounds#%1=%2").arg(i + 1).arg(busy[i]->rounds);
            }
        }
        log->add(QString("phase [%1]: pings posted=%2 delivered=%3 ui_latency_us avg=%4 max=%5%6").arg(name).arg(posted)
            .arg(lat.size()).arg(lat.isEmpty() ? 0 : sum / lat.size()).arg(max).arg(rounds));
        for (int i = 0; i < 2; ++i) {
            delete busy[i];
        }
    }

    pthread_t m_uiThread;
    UiPinger *m_pinger;
};

} // namespace

SelfTestCase *createSpikeS4()
{
    return new S4Case();
}

SelfTestCase *createSpikeS6()
{
    return new S6Case();
}

#include "selftestscheduler.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QSemaphore>
#include <QtCore/QStringList>
#include <QtCore/QThread>
#include <QtCore/QWaitCondition>
#include <QtCore/QVariantMap>

#include "core/inputcoalescer.h"
#include "core/renderscheduler.h"
#include "platform/importjob.h"
#include "platform/nativereaderengine.h"
#include "platform/nativeworkerpool.h"
#include "platform/sessiontoken.h"
#include "selftestcase.h"
#include "selfteststressparts.h"

namespace core = berryreader::core;

namespace {

/** Records its name when it runs (the order of execution is what the tests compare). */
class NamedJob : public NativeJob
{
public:
    NamedJob(QMutex *mutex, QStringList *log, const QString &name)
        : m_mutex(mutex), m_log(log), m_name(name) {}
    void run()
    {
        QMutexLocker lock(m_mutex);
        m_log->append(m_name);
    }

private:
    QMutex *m_mutex;
    QStringList *m_log;
    QString m_name;
};

/** Holds the worker until released, so the queue can be filled while it is busy. */
class GateJob : public NativeJob
{
public:
    GateJob(QSemaphore *started, QSemaphore *release) : m_started(started), m_release(release) {}
    void run()
    {
        m_started->release();
        m_release->acquire();
    }

private:
    QSemaphore *m_started;
    QSemaphore *m_release;
};

/** Pool plus the log its jobs write to. */
struct PoolFixture {
    PoolFixture() : session(1), pool(&session) { pool.start(QThread::NormalPriority); }
    ~PoolFixture() { pool.stopAndWait(); }

    /** Occupies the worker; returns once it is inside the gate job. */
    void closeGate()
    {
        pool.submit(new GateJob(&started, &release), core::kPrioInputVisible, session.current());
        started.acquire();
    }
    void openGate() { release.release(); }
    QStringList snapshot()
    {
        QMutexLocker lock(&mutex);
        return log;
    }
    void add(const QString &name, int priority, unsigned long group = 0, unsigned flags = 0,
             int sessionTicket = 0)
    {
        pool.submit(new NamedJob(&mutex, &log, name), priority,
                    sessionTicket != 0 ? sessionTicket : session.current(), group, flags);
    }

    SessionToken session;
    NativeWorkerPool pool;
    QMutex mutex;
    QStringList log;
    QSemaphore started;
    QSemaphore release;
};

/** QThread::msleep is protected in Qt 4.8: a timed wait on a condition nobody signals. */
void sleepMs(unsigned long ms)
{
    QMutex mutex;
    QWaitCondition never;
    QMutexLocker lock(&mutex);
    never.wait(&mutex, ms);
}

QString checkPriorities(QStringList *notes)
{
    PoolFixture f;
    f.closeGate();
    // Speculative work queued while the worker is busy ...
    f.add("preload-next", core::kPrioPreloadNext);
    f.add("preload-chapter", core::kPrioPreloadNextChapter);
    // ... is cancelled by the first visible job, which also outranks the older layout job.
    f.add("layout-1", core::kPrioLayoutVisible);
    f.add("input-1", core::kPrioInputVisible);
    f.add("layout-2", core::kPrioLayoutVisible);
    f.openGate();
    if (!f.pool.waitForIdle(5000)) {
        return "worker did not become idle";
    }
    const QStringList order = f.snapshot();
    if (order != (QStringList() << "input-1" << "layout-1" << "layout-2")) {
        return "wrong order or a speculative job ran before visible work: " + order.join(",");
    }
    // Alone, speculative work does run.
    f.add("preload-idle", core::kPrioIdle);
    if (!f.pool.waitForIdle(5000) || f.snapshot().last() != "preload-idle") {
        return "speculative job did not run when nothing else waited";
    }
    *notes << QString("input > layout > preload, %1 speculative job(s) cancelled")
                  .arg(f.pool.schedulerStats().droppedSpeculative);
    return QString();
}

QString checkSessionAndBarrier(QStringList *notes)
{
    PoolFixture f;
    f.closeGate();
    const int old = f.session.current();
    f.add("stale-move", core::kPrioInputVisible);
    f.add("kept-style", core::kPrioLayoutVisible, kGroupStyle, core::kTaskKeepWhenStale);
    f.session.advance();   // a book switch while both wait
    f.add("open", core::kPrioLayoutVisible, 0, core::kTaskBarrier);
    f.add("move-after-open", core::kPrioInputVisible);
    f.openGate();
    if (!f.pool.waitForIdle(5000)) {
        return "worker did not become idle";
    }
    const QStringList order = f.snapshot();
    if (order != (QStringList() << "kept-style" << "open" << "move-after-open")) {
        return "stale job ran, a kept job was lost, or input overtook the open: " + order.join(",");
    }
    if (old == f.session.current()) {
        return "session did not advance";
    }
    *notes << "stale jobs dropped, style kept, open barrier held back input";
    return QString();
}

QString checkIdle(QStringList *notes)
{
    PoolFixture f;
    f.add("one", core::kPrioLayoutVisible);
    if (!f.pool.waitForIdle(5000)) {
        return "worker did not become idle";
    }
    const unsigned long before = f.pool.jobsRun();
    sleepMs(300);
    if (f.pool.jobsRun() != before || f.pool.queueDepth() != 0 || !f.pool.isIdle()) {
        return "the worker ran something while nothing was queued";
    }
    *notes << "idle worker: 0 jobs in 300 ms";
    return QString();
}

QString checkCoalescer(QStringList *notes)
{
    core::InputCoalescer c;
    for (int i = 0; i < 100; ++i) {
        c.pushScroll(3);
    }
    c.pushStep(1);
    c.pushStep(1);
    c.pushScroll(-10);
    c.pushScroll(-10);
    c.pushStep(-1);
    int steps = 0;
    int firstScroll = 0;
    int secondScroll = 0;
    int index = 0;
    core::InputCommand cmd;
    while (c.pop(&cmd)) {
        if (cmd.kind == core::kInputStep) {
            ++steps;
        } else if (index == 0) {
            firstScroll = cmd.value;
        } else {
            secondScroll = cmd.value;
        }
        ++index;
    }
    if (steps != 3 || firstScroll != 300 || secondScroll != -20 || index != 5) {
        return "coalescer lost a discrete step or mis-merged a scroll";
    }
    *notes << "103 scroll events -> 2 commands, 3 of 3 page steps kept";
    return QString();
}

QString checkEngine(const QString &root, QStringList *notes)
{
    PoolFixture f;
    const QString fonts = QCoreApplication::applicationDirPath() + "/assets/fonts";
    NativeReaderEngine engine(root, fonts, &f.session);
    // Declared after the engine, so it joins the worker before the engine is destroyed even on
    // an early return.
    class StopOnExit {
    public:
        explicit StopOnExit(NativeWorkerPool *p) : m_pool(p) {}
        ~StopOnExit() { m_pool->stopAndWait(); }
    private:
        NativeWorkerPool *m_pool;
    } stopGuard(&f.pool);
    engine.setWorkerPool(&f.pool);
    engine.moveToThread(&f.pool);
    const int t = f.session.current();
    const int w = 400;
    const int h = 300;
    f.pool.submit(new SlotCallJob(&engine, "setViewportSize", t, w, h), core::kPrioLayoutVisible,
                  t, kGroupViewport, core::kTaskKeepWhenStale);
    // Preload and the frame budget exist only in paged mode (ReaderStyle defaults to scrolling).
    f.pool.submit(new SlotCallJob(&engine, "setStyle", t, QVariant(styleMap(20, "sepia", true))),
                  core::kPrioLayoutVisible, t, kGroupStyle, core::kTaskKeepWhenStale);
    f.pool.submit(new SlotCallJob(&engine, "openSample", t), core::kPrioLayoutVisible, t, 0,
                  core::kTaskBarrier);
    if (!f.pool.waitForIdle(30000)) {
        return "sample did not open and preload in time";
    }
    if (engine.preloadedFrameCount() < 1 ||
        engine.preloadedFrameBytes() != static_cast<unsigned long long>(w) * h * 4 *
            engine.preloadedFrameCount() ||
        engine.cacheUsedBytes(core::kCacheBuffers) != engine.preloadedFrameBytes()) {
        return "no next-page frame was preloaded (or it was not charged to the buffers budget)";
    }

    // Render on demand: a move that cannot go anywhere (page 1, backwards) paints and sends nothing.
    const unsigned long painted = engine.framesPainted();
    f.pool.submit(new SlotCallJob(&engine, "move", t, -1), core::kPrioInputVisible, t);
    f.pool.waitForIdle(10000);
    if (engine.framesUnchanged() != 1 || engine.framesPainted() != painted) {
        return "an unchanged page was painted again";
    }

    // A preloaded frame is shown without painting: step forward twice.
    const unsigned long used = engine.preloadedFramesUsed();
    for (int i = 0; i < 2; ++i) {
        f.pool.submit(new SlotCallJob(&engine, "move", t, 1), core::kPrioInputVisible, t);
        if (!f.pool.waitForIdle(10000)) {
            return "page step did not finish";
        }
    }
    if (engine.preloadedFramesUsed() < used + 1) {
        return "a page step did not use the preloaded frame";
    }
    if (engine.preloadedFrameCount() > 2) {
        return "balanced profile keeps at most one frame each way";
    }

    // Eco: no previous-page frame.
    f.pool.setProfile(core::kProfileEco);
    f.pool.submit(new SlotCallJob(&engine, "move", t, 1), core::kPrioInputVisible, t);
    if (!f.pool.waitForIdle(10000) || engine.preloadedFrameCount() > 1) {
        return "eco profile kept more than the next-page frame";
    }
    f.pool.setProfile(core::kProfileBalanced);

    // Visible work cancels queued preloads instead of waiting behind them.
    f.closeGate();
    const unsigned long dropped = f.pool.schedulerStats().droppedSpeculative;
    f.pool.submit(new SlotCallJob(&engine, "preload", t, static_cast<int>(core::kPreloadPageNext)),
                  core::kPrioPreloadNext, t, kPreloadGroupBase);
    f.pool.submit(new SlotCallJob(&engine, "move", t, 1), core::kPrioInputVisible, t);
    f.openGate();
    if (!f.pool.waitForIdle(10000) || f.pool.schedulerStats().droppedSpeculative <= dropped) {
        return "a queued preload was not cancelled by visible work";
    }

    // Static page: nothing runs and nothing is painted while idle.
    const unsigned long jobs = f.pool.jobsRun();
    const unsigned long paintedNow = engine.framesPainted();
    sleepMs(300);
    if (f.pool.jobsRun() != jobs || engine.framesPainted() != paintedNow || !f.pool.isIdle()) {
        return "frames or jobs appeared on a static page";
    }
    f.pool.stopAndWait();
    engine.shutdown();
    if (engine.cacheUsedBytes(core::kCacheBuffers) != 0) {
        return "shutdown left preloaded frames charged";
    }
    *notes << QString("preload frames %1 used, %2 unchanged skipped, static page 0 jobs/frames in 300 ms")
                  .arg(engine.preloadedFramesUsed()).arg(engine.framesUnchanged());
    return QString();
}

class SchedulerCase : public SelfTestCase
{
public:
    QString id() const { return "scheduler"; }
    QString englishName() const { return "Priority scheduling, preload and input coalescing"; }
    QString title() const
    {
        return QCoreApplication::translate("SelfTest", "Scheduler and input");
    }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks that visible work runs before preloads and cancels them, stale jobs are dropped, an idle page runs no jobs or frames, page steps survive input coalescing, and preloaded or unchanged pages are not painted again.");
    }
    int timeoutMs() const { return 90000; }

    SelfTestOutcome execute()
    {
        const QString root = QDir::currentPath() + "/data/selftest-scheduler";
        ImportJob::removeTree(root);
        QDir().mkpath(root);
        QStringList notes;
        QString error = checkPriorities(&notes);
        if (error.isEmpty()) {
            error = checkSessionAndBarrier(&notes);
        }
        if (error.isEmpty()) {
            error = checkIdle(&notes);
        }
        if (error.isEmpty()) {
            error = checkCoalescer(&notes);
        }
        if (error.isEmpty()) {
            error = checkEngine(root, &notes);
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(core::kStatusFail, error);
        }
        return SelfTestOutcome(core::kStatusPass, notes.join("; "));
    }
};

} // namespace

SelfTestCase *createSchedulerSelfTest()
{
    return new SchedulerCase();
}

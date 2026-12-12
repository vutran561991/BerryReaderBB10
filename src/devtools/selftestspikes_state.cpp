// Device spikes S3 (BatteryInfo / SdCardInfo) and S7 (background behaviour).
// Debug builds only (BR_DEVTOOLS), throwaway.

#include "selftestspikes_state.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QThread>

#include <bb/cascades/Application>
#include <bb/device/BatteryInfo>
#include <bb/device/SdCardInfo>
#include <unistd.h>

#include "selftestspikes_cases.h"

using namespace spike;

/** A plain thread (no event loop) that beats once a second and logs gaps, bounded by maxBeats. */
class SpikeHeartbeat : public QThread
{
public:
    SpikeHeartbeat(Log *log, int maxBeats) : m_log(log), m_maxBeats(maxBeats) {}
    void stop() { m_stop.fetchAndStoreOrdered(1); }

    void run()
    {
        long long last = monoUs();
        for (int beat = 1; beat <= m_maxBeats; ++beat) {
            for (int slice = 0; slice < 10 && m_stop.fetchAndAddOrdered(0) == 0; ++slice) {
                usleep(100000);
            }
            if (m_stop.fetchAndAddOrdered(0) != 0) {
                return;
            }
            const long long now = monoUs();
            const long long gap = now - last;
            last = now;
            if (gap > 1500000) {
                m_log->add(QString("worker-thread heartbeat #%1: GAP %2 ms (expected about 1000), wall_ms=%3")
                    .arg(beat).arg(gap / 1000).arg(wallMs()));
            } else if (beat % 10 == 0) {
                m_log->add(QString("worker-thread heartbeat #%1: gap %2 ms, wall_ms=%3").arg(beat).arg(gap / 1000).arg(wallMs()));
            }
        }
    }

private:
    Log *m_log;
    int m_maxBeats;
    QAtomicInt m_stop;
};

SpikeStateWatcher::SpikeStateWatcher(Mode mode, int maxBeats, QObject *parent)
    : QObject(parent)
    , m_mode(mode)
    , m_maxBeats(maxBeats)
    , m_beats(0)
    , m_lastBeatUs(monoUs())
    , m_startUs(m_lastBeatUs)
    , m_log(mode == kDevice ? "S3" : "S7")
    , m_battery(0)
    , m_sd(0)
    , m_thread(0)
{
    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (app) {
        connect(app, SIGNAL(thumbnail()), this, SLOT(onThumbnail()));
        connect(app, SIGNAL(fullscreen()), this, SLOT(onFullscreen()));
        connect(app, SIGNAL(invisible()), this, SLOT(onInvisible()));
        connect(app, SIGNAL(asleep()), this, SLOT(onAsleep()));
        connect(app, SIGNAL(awake()), this, SLOT(onAwake()));
    } else {
        m_log.add("bb::cascades::Application::instance() is null: no app state signals");
    }
    m_log.add(QString("start wall_ms=%1 maxBeats=%2 (minimise the app and come back while this runs)").arg(wallMs()).arg(maxBeats));

    if (mode == kDevice) {
        m_battery = new bb::device::BatteryInfo(this);
        m_sd = new bb::device::SdCardInfo(this);
        connect(m_battery, SIGNAL(levelChanged(int,int)), this, SLOT(onBatteryLevel(int,int)));
        connect(m_battery, SIGNAL(conditionChanged(int)), this, SLOT(onBatteryCondition(int)));
        connect(m_battery, SIGNAL(presentChanged(bool)), this, SLOT(onBatteryPresent(bool)));
        connect(m_sd, SIGNAL(stateChanged(int)), this, SLOT(onSdState(int)));
        connect(m_sd, SIGNAL(activityChanged(int)), this, SLOT(onSdActivity(int)));
        m_log.add("API: bb::device::BatteryInfo, bb::device::SdCardInfo from -lbbdevice (constructed on the UI thread); it linked and loaded if this line appears");
        snapshot("initial");
    } else {
        m_log.add("API: UI-thread QTimer 1 s heartbeat + plain QThread 1 s heartbeat; app state signals of bb::cascades::Application");
        m_thread = new SpikeHeartbeat(&m_log, maxBeats);
        m_thread->start();
    }
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(onBeat()));
    m_timer.start(mode == kDevice ? 2000 : 1000);
}

SpikeStateWatcher::~SpikeStateWatcher()
{
    m_timer.stop();
    if (m_thread) {
        m_thread->stop();
        m_thread->wait(3000);
        delete m_thread;
    }
}

QString SpikeStateWatcher::summary() const
{
    return m_log.summary();
}

void SpikeStateWatcher::onBeat()
{
    ++m_beats;
    const long long now = monoUs();
    const long long gap = now - m_lastBeatUs;
    m_lastBeatUs = now;
    const long long expectedMs = (m_mode == kDevice) ? 2000 : 1000;
    if (m_mode == kBackground) {
        if (gap > expectedMs * 1500) {
            m_log.add(QString("ui-thread heartbeat #%1: GAP %2 ms (expected about %3), since_start_ms=%4 wall_ms=%5")
                .arg(m_beats).arg(gap / 1000).arg(expectedMs).arg((now - m_startUs) / 1000).arg(wallMs()));
        } else if (m_beats % 10 == 0) {
            m_log.add(QString("ui-thread heartbeat #%1: gap %2 ms, since_start_ms=%3 wall_ms=%4")
                .arg(m_beats).arg(gap / 1000).arg((now - m_startUs) / 1000).arg(wallMs()));
        }
    } else if (m_beats % 5 == 0) {
        snapshot("periodic");
    }
    if (m_beats >= m_maxBeats) {
        m_timer.stop();
        m_log.add("heartbeat stopped (bound reached)");
    }
}

void SpikeStateWatcher::appState(const char *name)
{
    m_log.add(QString("app state -> %1 at since_start_ms=%2 wall_ms=%3").arg(QString::fromLatin1(name))
        .arg((monoUs() - m_startUs) / 1000).arg(wallMs()));
    if (m_mode == kDevice) {
        snapshot(name);
    }
}

void SpikeStateWatcher::snapshot(const char *why)
{
    if (!m_battery || !m_sd) {
        return;
    }
    m_log.add(QString("snapshot[%1] battery level=%2 charging=%3 present=%4 condition=%5 fullChargeCapacity=%6 cycleCount=%7 temperature=%8 | sd state=%9 activity=%10")
        .arg(QString::fromLatin1(why)).arg(m_battery->level()).arg(static_cast<int>(m_battery->chargingState()))
        .arg(m_battery->isPresent()).arg(static_cast<int>(m_battery->condition())).arg(m_battery->fullChargeCapacity())
        .arg(m_battery->cycleCount()).arg(static_cast<double>(m_battery->temperature()), 0, 'f', 1)
        .arg(static_cast<int>(m_sd->state())).arg(static_cast<int>(m_sd->activity())));
}

void SpikeStateWatcher::onThumbnail() { appState("thumbnail"); }
void SpikeStateWatcher::onFullscreen() { appState("fullscreen"); }
void SpikeStateWatcher::onInvisible() { appState("invisible"); }
void SpikeStateWatcher::onAsleep() { appState("asleep"); }
void SpikeStateWatcher::onAwake() { appState("awake"); }

void SpikeStateWatcher::onBatteryLevel(int level, int chargingState)
{
    m_log.add(QString("signal BatteryInfo::levelChanged level=%1 chargingState=%2 wall_ms=%3").arg(level).arg(chargingState).arg(wallMs()));
}

void SpikeStateWatcher::onBatteryCondition(int condition)
{
    m_log.add(QString("signal BatteryInfo::conditionChanged %1").arg(condition));
}

void SpikeStateWatcher::onBatteryPresent(bool present)
{
    m_log.add(QString("signal BatteryInfo::presentChanged %1").arg(present));
}

void SpikeStateWatcher::onSdState(int state)
{
    m_log.add(QString("signal SdCardInfo::stateChanged %1 (0 unknown, 1 mounted, 2 unmounted) wall_ms=%2").arg(state).arg(wallMs()));
}

void SpikeStateWatcher::onSdActivity(int activity)
{
    m_log.add(QString("signal SdCardInfo::activityChanged %1 (0 unknown, 1 idle, 2 busy) wall_ms=%2").arg(activity).arg(wallMs()));
}

namespace {

/** Event spike on the UI thread: S3 (device info) or S7 (background); the result is read when time is up. */
class WatchCase : public SelfTestCase
{
public:
    WatchCase(bool device) : m_device(device), m_watcher(0) {}
    ~WatchCase() { delete m_watcher; }

    QString id() const { return m_device ? "spike-s3" : "spike-s7"; }
    QString englishName() const
    {
        return m_device ? "Spike S3: BatteryInfo and SdCardInfo" : "Spike S7: background behaviour";
    }
    QString title() const { return m_device ? "Spike S3: battery + SD info" : "Spike S7: background"; }
    QString hint() const
    {
        return m_device
            ? "Logs battery and SD card values for 30 s. Minimise the app for a few seconds and come back; plug or unplug the charger and the card."
            : "Runs 90 s of heartbeats. Minimise the app (go to the home screen), wait 60 s, come back; the log shows gaps.";
    }
    bool needsEvents() const { return true; }
    int timeoutMs() const { return m_device ? 32000 : 95000; }

    void startListening()
    {
        delete m_watcher;
        m_watcher = new SpikeStateWatcher(m_device ? SpikeStateWatcher::kDevice : SpikeStateWatcher::kBackground,
                                          m_device ? 15 : 90);
    }

    SelfTestOutcome timedOut()
    {
        if (!m_watcher) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "watcher was not started");
        }
        m_watcher->log()->add("end of run");
        const QString text = m_watcher->summary();
        delete m_watcher;
        m_watcher = 0;
        return SelfTestOutcome(berryreader::core::kStatusManual, "Spike log, review by hand (no verdict): " + text);
    }

private:
    bool m_device;
    SpikeStateWatcher *m_watcher;
};

} // namespace

SelfTestCase *createSpikeS3()
{
    return new WatchCase(true);
}

SelfTestCase *createSpikeS7()
{
    return new WatchCase(false);
}

#ifndef BERRYREADER_DEVTOOLS_SELFTESTSPIKES_STATE_H
#define BERRYREADER_DEVTOOLS_SELFTESTSPIKES_STATE_H

// Debug builds only (BR_DEVTOOLS). Helper of the spikes S3 and S7 (UI thread QObject).

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "selftestspikes_common.h"

class SpikeHeartbeat;
namespace bb { namespace device { class BatteryInfo; class SdCardInfo; } }

/**
 * Lives on the UI thread for one S3 or S7 run. It logs, with timestamps, the app state signals
 * (thumbnail, fullscreen, invisible, asleep, awake), and
 *  - Device mode (S3): the values and change signals of bb::device::BatteryInfo and SdCardInfo, with a
 *    snapshot at every app state change;
 *  - Background mode (S7): a 1 s heartbeat on the UI thread and one on a plain thread, so a gap
 *    shows when the process (or only the UI thread) stops running.
 * Everything is bounded: the timers and the thread stop after `maxBeats` beats.
 */
class SpikeStateWatcher : public QObject
{
    Q_OBJECT
public:
    enum Mode { kDevice, kBackground };

    SpikeStateWatcher(Mode mode, int maxBeats, QObject *parent = 0);
    ~SpikeStateWatcher();

    /** The log lines so far, joined (bounded). */
    QString summary() const;
    spike::Log *log() { return &m_log; }

private Q_SLOTS:
    void onBeat();
    void onThumbnail();
    void onFullscreen();
    void onInvisible();
    void onAsleep();
    void onAwake();
    void onBatteryLevel(int level, int chargingState);
    void onBatteryCondition(int condition);
    void onBatteryPresent(bool present);
    void onSdState(int state);
    void onSdActivity(int activity);

private:
    void appState(const char *name);
    void snapshot(const char *why);

    Mode m_mode;
    int m_maxBeats;
    int m_beats;
    long long m_lastBeatUs;
    long long m_startUs;
    spike::Log m_log;
    QTimer m_timer;
    bb::device::BatteryInfo *m_battery;
    bb::device::SdCardInfo *m_sd;
    SpikeHeartbeat *m_thread;
};

#endif

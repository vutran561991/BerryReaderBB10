#ifndef BERRYREADER_PLATFORM_SYSTEMSENSORS_H
#define BERRYREADER_PLATFORM_SYSTEMSENSORS_H

#include <QtCore/QObject>
#include <QtCore/QTimer>

#include "core/governorfeed.h"

namespace bb { namespace device { class BatteryInfo; class SdCardInfo; } }

/**
 * The device sensors of the resource governor: the battery level and charging
 * state (bb::device::BatteryInfo) and the SD card state (bb::device::SdCardInfo) from the SDK's
 * libbbdevice, behind core::ISystemSensors so host tests use a fake. UI thread only (both SDK
 * objects are created and read there); it pushes plain values into GovernorControl.
 *
 * Spike S3 (do the signals fire, how often, across a background transition) has no device result
 * yet. So both ways are used [UNVERIFIED, GUESS]: the SDK signals refresh the readings at once, and
 * ONE slow backstop timer (kBackstopMs, only while the app is in the foreground, never a busy
 * poll) re-reads them in case a signal never comes. If libbbdevice cannot be used the readings
 * stay "unknown" and the governor applies no battery rule (the conservative fixed caps of the
 * context alone).
 *
 * Battery temperature is only written to the debug log (BR_DEVTOOLS builds), never used.
 */
class SystemSensors : public QObject, public berryreader::core::ISystemSensors
{
    Q_OBJECT

public:
    /** Interval of the backstop timer (ms): once a minute. */
    static const int kBackstopMs = 60000;

    explicit SystemSensors(QObject *parent = 0);

    bool read(berryreader::core::SensorReading *out);

    /** The app is in the foreground (true: read now and run the backstop timer) or not (timer stops). */
    void setActive(bool active);

Q_SIGNALS:
    /** The SD card became mounted (again): books on it may be available now. */
    void sdCardMounted();

private Q_SLOTS:
    void refresh();

private:
    bb::device::BatteryInfo *m_battery;
    bb::device::SdCardInfo *m_sd;
    QTimer m_backstop;
    int m_lastSdState;
};

#endif

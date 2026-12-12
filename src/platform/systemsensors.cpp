#include "systemsensors.h"

#include <QtCore/QDebug>

#include <bb/device/BatteryInfo>
#include <bb/device/SdCardInfo>

#include "governorcontrol.h"

namespace core = berryreader::core;

SystemSensors::SystemSensors(QObject *parent)
    : QObject(parent)
    , m_battery(new bb::device::BatteryInfo(this))
    , m_sd(new bb::device::SdCardInfo(this))
    , m_lastSdState(core::kSdUnknown)
{
    // The protected (int, int) signals are the ones the device spike S3 connected; the public ones
    // carry SDK enum types. refresh() ignores the arguments and reads the current values.
    connect(m_battery, SIGNAL(levelChanged(int, int)), this, SLOT(refresh()));
    connect(m_battery, SIGNAL(presentChanged(bool)), this, SLOT(refresh()));
    connect(m_sd, SIGNAL(stateChanged(int)), this, SLOT(refresh()));
    m_backstop.setInterval(kBackstopMs);
    connect(&m_backstop, SIGNAL(timeout()), this, SLOT(refresh()));
    core::SensorReading first;
    if (read(&first)) {
        m_lastSdState = first.sdState;
    }
    refresh();
}

bool SystemSensors::read(core::SensorReading *out)
{
    if (!out) {
        return false;
    }
    core::SensorReading reading;
    reading.batteryPercent = m_battery->isPresent() ? m_battery->level() : -1;
    reading.chargingState = static_cast<int>(m_battery->chargingState());
    reading.sdState = static_cast<int>(m_sd->state());
    reading.temperatureC = static_cast<double>(m_battery->temperature());
    reading.hasTemperature = true;
    *out = reading;
    return true;
}

void SystemSensors::setActive(bool active)
{
    if (active) {
        refresh();
        if (!m_backstop.isActive()) {
            m_backstop.start();
        }
    } else {
        m_backstop.stop();
    }
}

void SystemSensors::refresh()
{
    core::SensorReading reading;
    if (!read(&reading)) {
        return;
    }
    GovernorControl::instance().setBattery(reading.batteryPercent,
                                           core::chargingFromState(reading.chargingState));
#ifdef BR_DEVTOOLS
    // Logged only: readings and temperature never decide anything.
    qDebug("[gov] battery level=%d charging_state=%d temperature_c=%.1f sd_state=%d",
           reading.batteryPercent, reading.chargingState, reading.temperatureC, reading.sdState);
#endif
    if (reading.sdState != m_lastSdState) {
        const bool nowMounted = reading.sdState == core::kSdMounted;
        m_lastSdState = reading.sdState;
        if (nowMounted) {
            emit sdCardMounted();
        }
    }
}

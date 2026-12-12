#ifndef BERRYREADER_CORE_GOVERNORFEED_H
#define BERRYREADER_CORE_GOVERNORFEED_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The context feed of the resource governor. The UI thread reports what happens
// (a page turn, a scroll, the app going to the background, a battery reading); this class keeps those
// facts and turns them into core::GovernorInputs at any moment. Interaction events have no "end"
// signal, so they are held for a short time (a scroll for kScrollHoldMs, a page turn for
// kPageTurnHoldMs) and expire by themselves. The platform wraps one instance in a mutex; this class
// is not thread safe. The sensor interface lets host tests replace libbbdevice with a fake.

#include <string>

#include "resourcegovernor.h"

namespace berryreader {
namespace core {

/** Charging states, the numbers of bb::device::BatteryChargingState::Type (SDK 10.3.1). */
enum SensorCharging {
    kChargingUnknown = 0,
    kChargingNotCharging = 1,
    kChargingCharging = 2,
    kChargingDischarging = 3,
    kChargingFull = 4
};

/** SD card states, the numbers of bb::device::SdCardState::Type (SDK 10.3.1). */
enum SdCardCode {
    kSdUnknown = 0,
    kSdMounted = 1,
    kSdUnmounted = 2,
    kSdBusy = 3
};

/** One reading of the device sensors. Temperature is for the debug log only (never a pause input). */
struct SensorReading {
    SensorReading()
        : batteryPercent(-1), chargingState(kChargingUnknown), sdState(kSdUnknown),
          hasTemperature(false), temperatureC(0.0) {}

    int batteryPercent;    ///< 0..100, -1 = unknown.
    int chargingState;     ///< A SensorCharging value.
    int sdState;           ///< An SdCardCode value.
    bool hasTemperature;
    double temperatureC;
};

/** Source of the device readings (libbbdevice on the device, a fake in host tests). */
class ISystemSensors
{
public:
    virtual ~ISystemSensors() {}
    /** Reads the sensors now. False when none could be read (`out` is then left unchanged). */
    virtual bool read(SensorReading *out) = 0;
};

/** Hold times of the interaction flags, milliseconds (a guess to be tuned on the Passport). */
const unsigned long kScrollHoldMs = 300;
const unsigned long kPageTurnHoldMs = 250;

/** Free space (bytes) under which the disk counts as low, and the level that releases it again. */
const long long kLowDiskEnterBytes = 64LL * 1024 * 1024;   // [GUESS: tune on the device]
const long long kLowDiskLeaveBytes = 96LL * 1024 * 1024;

/** True when the charging state means the device is on a charger (charging or full). */
bool chargingFromState(int chargingState);

/** The next low-disk flag for `freeBytes` with hysteresis; a negative (unknown) value changes nothing. */
bool lowDiskNext(long long freeBytes, bool wasLow);

/**
 * The governor context of a page, by its QML objectName: the reader and the pages opened from it
 * count as static reading, the settings pages as Settings, everything else (including a name that
 * is not known) as Library idle. The host test lists every objectName of the QML files in assets.
 */
GovernorContext governorContextForPage(const std::string &objectName);

/** The facts the governor needs, collected from the UI thread. */
class GovernorFeed
{
public:
    GovernorFeed();

    void setProfile(GovernorProfile profile);
    void setContext(GovernorContext context);
    /**
     * The page on top changed. An empty name (a dialog or sheet took the top, a tab left the pane,
     * the shell is closing) keeps the previous context, so a dialog over the reader does not raise
     * the cap; a name that is not known counts as Library idle (governorContextForPage).
     */
    void setTopPage(const std::string &objectName);
    void setBackground(bool background);
    void setPauseAll(bool paused);
    void setBookOpening(bool opening);
    void setLowMemory(bool low);
    void setLowDisk(bool low);
    bool lowDisk() const { return m_lowDisk; }
    /** A battery reading: `percent` -1 = unknown. */
    void setBattery(int percent, bool charging);
    /** Takes the battery fields of a sensor reading. */
    void applyReading(const SensorReading &reading);

    /** A scroll event at `nowMicros` (monotonic wall time): scrolling holds for kScrollHoldMs. */
    void noteScroll(unsigned long long nowMicros);
    /** A page turn at `nowMicros`: it holds for kPageTurnHoldMs. */
    void notePageTurn(unsigned long long nowMicros);

    /** The inputs for the governor at `nowMicros`; `shareCount` is the number of working threads. */
    GovernorInputs snapshot(unsigned long long nowMicros, int shareCount) const;

private:
    GovernorProfile m_profile;
    GovernorContext m_context;
    bool m_background;
    bool m_pauseAll;
    bool m_bookOpening;
    bool m_lowMemory;
    bool m_lowDisk;
    int m_batteryPercent;
    bool m_charging;
    bool m_haveScroll;
    bool m_havePageTurn;
    unsigned long long m_scrollUntil;
    unsigned long long m_pageTurnUntil;
};

} // namespace core
} // namespace berryreader

#endif

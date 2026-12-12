#include "governorfeed.h"

namespace berryreader {
namespace core {

namespace {

bool isOneOf(const std::string &name, const char *const *names, int count)
{
    for (int i = 0; i < count; ++i) {
        if (name == names[i]) {
            return true;
        }
    }
    return false;
}

} // namespace

bool chargingFromState(int chargingState)
{
    return chargingState == kChargingCharging || chargingState == kChargingFull;
}

bool lowDiskNext(long long freeBytes, bool wasLow)
{
    if (freeBytes < 0) {
        return wasLow;
    }
    return wasLow ? freeBytes < kLowDiskLeaveBytes : freeBytes < kLowDiskEnterBytes;
}

GovernorContext governorContextForPage(const std::string &objectName)
{
    static const char *const reading[] = {"readerPage", "tocPage", "bookmarksPage", "searchPage"};
    static const char *const settings[] = {"settingsPage", "resourceUsePage", "storagePage",
                                           "controlsPage", "fontsPage", "aboutPage",
                                           "customPaperPage", "paragraphLayoutPage"};
    if (isOneOf(objectName, reading, 4)) {
        return kContextStaticReading;
    }
    if (isOneOf(objectName, settings, 8)) {
        return kContextSettings;
    }
    return kContextLibraryIdle;
}

GovernorFeed::GovernorFeed()
    : m_profile(kProfileBalanced), m_context(kContextLibraryIdle), m_background(false),
      m_pauseAll(false), m_bookOpening(false), m_lowMemory(false), m_lowDisk(false),
      m_batteryPercent(-1), m_charging(false), m_haveScroll(false), m_havePageTurn(false),
      m_scrollUntil(0), m_pageTurnUntil(0)
{
}

void GovernorFeed::setProfile(GovernorProfile profile) { m_profile = profile; }
void GovernorFeed::setContext(GovernorContext context) { m_context = context; }

void GovernorFeed::setTopPage(const std::string &objectName)
{
    if (objectName.empty()) {
        return;
    }
    m_context = governorContextForPage(objectName);
}
void GovernorFeed::setBackground(bool background) { m_background = background; }
void GovernorFeed::setPauseAll(bool paused) { m_pauseAll = paused; }
void GovernorFeed::setBookOpening(bool opening) { m_bookOpening = opening; }
void GovernorFeed::setLowMemory(bool low) { m_lowMemory = low; }
void GovernorFeed::setLowDisk(bool low) { m_lowDisk = low; }

void GovernorFeed::setBattery(int percent, bool charging)
{
    m_batteryPercent = percent < 0 ? -1 : (percent > 100 ? 100 : percent);
    m_charging = charging;
}

void GovernorFeed::applyReading(const SensorReading &reading)
{
    setBattery(reading.batteryPercent, chargingFromState(reading.chargingState));
}

void GovernorFeed::noteScroll(unsigned long long nowMicros)
{
    m_haveScroll = true;
    m_scrollUntil = nowMicros + static_cast<unsigned long long>(kScrollHoldMs) * 1000;
}

void GovernorFeed::notePageTurn(unsigned long long nowMicros)
{
    m_havePageTurn = true;
    m_pageTurnUntil = nowMicros + static_cast<unsigned long long>(kPageTurnHoldMs) * 1000;
}

GovernorInputs GovernorFeed::snapshot(unsigned long long nowMicros, int shareCount) const
{
    GovernorInputs in;
    in.profile = m_profile;
    in.context = m_context;
    in.batteryPercent = m_batteryPercent;
    in.charging = m_charging;
    in.scrolling = m_haveScroll && nowMicros < m_scrollUntil;
    in.pageTurn = m_havePageTurn && nowMicros < m_pageTurnUntil;
    in.bookOpening = m_bookOpening;
    in.background = m_background;
    in.lowMemory = m_lowMemory;
    in.lowDisk = m_lowDisk;
    in.pauseAll = m_pauseAll;
    in.shareCount = shareCount < 1 ? 1 : shareCount;
    return in;
}

} // namespace core
} // namespace berryreader

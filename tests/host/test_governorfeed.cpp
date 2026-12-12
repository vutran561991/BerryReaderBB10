// The context feed of the resource governor, with a fake sensor source.
#include "doctest.h"

#include "core/governorfeed.h"

using namespace berryreader::core;

namespace {

/** A sensor source the test sets by hand (stands in for libbbdevice). */
class FakeSensors : public ISystemSensors
{
public:
    FakeSensors() : works(true) {}
    bool read(SensorReading *out)
    {
        if (!works) {
            return false;
        }
        *out = reading;
        return true;
    }
    bool works;
    SensorReading reading;
};

} // namespace

TEST_CASE("charging counts for the charging and full states only")
{
    CHECK(chargingFromState(kChargingCharging));
    CHECK(chargingFromState(kChargingFull));
    CHECK_FALSE(chargingFromState(kChargingUnknown));
    CHECK_FALSE(chargingFromState(kChargingNotCharging));
    CHECK_FALSE(chargingFromState(kChargingDischarging));
}

TEST_CASE("a fake sensor feeds the battery of the snapshot")
{
    FakeSensors sensors;
    sensors.reading.batteryPercent = 15;
    sensors.reading.chargingState = kChargingDischarging;
    GovernorFeed feed;
    SensorReading got;
    REQUIRE(sensors.read(&got));
    feed.applyReading(got);
    GovernorInputs in = feed.snapshot(1000, 1);
    CHECK(in.batteryPercent == 15);
    CHECK_FALSE(in.charging);

    sensors.reading.chargingState = kChargingCharging;
    REQUIRE(sensors.read(&got));
    feed.applyReading(got);
    CHECK(feed.snapshot(1000, 1).charging);

    sensors.works = false;                    // a failed read leaves the last values
    CHECK_FALSE(sensors.read(&got));
    CHECK(feed.snapshot(1000, 1).batteryPercent == 15);
}

TEST_CASE("battery values are clamped and an unknown level stays -1")
{
    GovernorFeed feed;
    feed.setBattery(250, false);
    CHECK(feed.snapshot(0, 1).batteryPercent == 100);
    feed.setBattery(-7, true);
    CHECK(feed.snapshot(0, 1).batteryPercent == -1);
    SensorReading unknown;                    // defaults: level unknown
    feed.applyReading(unknown);
    CHECK(feed.snapshot(0, 1).batteryPercent == -1);
}

TEST_CASE("scroll and page turn hold for a short time and then expire")
{
    GovernorFeed feed;
    CHECK_FALSE(feed.snapshot(0, 1).scrolling);       // never scrolled, even at time zero
    CHECK_FALSE(feed.snapshot(0, 1).pageTurn);
    feed.noteScroll(1000000);
    feed.notePageTurn(1000000);
    CHECK(feed.snapshot(1000000, 1).scrolling);
    CHECK(feed.snapshot(1000000, 1).pageTurn);
    CHECK(feed.snapshot(1000000 + kPageTurnHoldMs * 1000 - 1, 1).pageTurn);
    CHECK_FALSE(feed.snapshot(1000000 + kPageTurnHoldMs * 1000, 1).pageTurn);
    CHECK(feed.snapshot(1000000 + kScrollHoldMs * 1000 - 1, 1).scrolling);
    CHECK_FALSE(feed.snapshot(1000000 + kScrollHoldMs * 1000, 1).scrolling);
    feed.noteScroll(2000000);                          // a new event extends the hold
    CHECK(feed.snapshot(2000000 + 1000, 1).scrolling);
}

TEST_CASE("the flags and the profile reach the snapshot")
{
    GovernorFeed feed;
    feed.setProfile(kProfileEco);
    feed.setContext(kContextSettings);
    feed.setBackground(true);
    feed.setPauseAll(true);
    feed.setBookOpening(true);
    feed.setLowMemory(true);
    feed.setLowDisk(true);
    const GovernorInputs in = feed.snapshot(5, 3);
    CHECK(in.profile == kProfileEco);
    CHECK(in.context == kContextSettings);
    CHECK(in.background);
    CHECK(in.pauseAll);
    CHECK(in.bookOpening);
    CHECK(in.lowMemory);
    CHECK(in.lowDisk);
    CHECK(feed.lowDisk());
    CHECK(in.shareCount == 3);
    CHECK(feed.snapshot(5, 0).shareCount == 1);        // below 1 counts as 1
    feed.setBackground(false);
    feed.setLowMemory(false);
    CHECK_FALSE(feed.snapshot(5, 1).background);
    CHECK_FALSE(feed.snapshot(5, 1).lowMemory);
}

TEST_CASE("low disk uses a margin and ignores an unknown value")
{
    CHECK_FALSE(lowDiskNext(kLowDiskEnterBytes, false));      // at the limit: not yet low
    CHECK(lowDiskNext(kLowDiskEnterBytes - 1, false));
    CHECK(lowDiskNext(kLowDiskEnterBytes + 1, true));          // still low inside the margin
    CHECK(lowDiskNext(kLowDiskLeaveBytes - 1, true));
    CHECK_FALSE(lowDiskNext(kLowDiskLeaveBytes, true));
    CHECK(lowDiskNext(-1, true));                              // unknown: unchanged
    CHECK_FALSE(lowDiskNext(-1, false));
}

TEST_CASE("pages map to a governor context")
{
    CHECK(governorContextForPage("readerPage") == kContextStaticReading);
    CHECK(governorContextForPage("tocPage") == kContextStaticReading);
    CHECK(governorContextForPage("settingsPage") == kContextSettings);
    CHECK(governorContextForPage("resourceUsePage") == kContextSettings);
    CHECK(governorContextForPage("libraryPage") == kContextLibraryIdle);
    CHECK(governorContextForPage("") == kContextLibraryIdle);
    CHECK(governorContextForPage("somethingNew") == kContextLibraryIdle);
}

TEST_CASE("an empty top page keeps the previous context; an unknown name falls back to Library idle")
{
    GovernorFeed feed;
    feed.setTopPage("readerPage");
    CHECK(feed.snapshot(0, 1).context == kContextStaticReading);
    feed.setTopPage("");                                // a dialog or sheet took the top
    CHECK(feed.snapshot(0, 1).context == kContextStaticReading);
    feed.setTopPage("settingsPage");
    feed.setTopPage("");
    CHECK(feed.snapshot(0, 1).context == kContextSettings);
    feed.setTopPage("somethingNew");                    // unknown: Library idle
    CHECK(feed.snapshot(0, 1).context == kContextLibraryIdle);
}

TEST_CASE("every objectName of assets/*.qml has the intended governor context")
{
    // Cross-checked against `objectName:` in assets/*.qml (22 pages and sheets). A new page must be
    // added here; one that is not listed counts as Library idle.
    static const char *const reading[] = {"readerPage", "tocPage", "bookmarksPage", "searchPage"};
    static const char *const settings[] = {"settingsPage", "resourceUsePage", "storagePage",
                                           "controlsPage", "fontsPage", "aboutPage",
                                           "customPaperPage", "paragraphLayoutPage"};
    static const char *const library[] = {"libraryPage", "bookDetailsPage", "bookEditPage",
                                          "folderBrowserPage", "librarySourcesPage", "lookupPage",
                                          "goToSheet", "paperSheet", "stylePreview",
                                          "typographySheet"};
    for (size_t i = 0; i < sizeof(reading) / sizeof(reading[0]); ++i) {
        CHECK(governorContextForPage(reading[i]) == kContextStaticReading);
    }
    for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i) {
        CHECK(governorContextForPage(settings[i]) == kContextSettings);
    }
    for (size_t i = 0; i < sizeof(library) / sizeof(library[0]); ++i) {
        CHECK(governorContextForPage(library[i]) == kContextLibraryIdle);
    }
}

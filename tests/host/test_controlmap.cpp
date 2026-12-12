#include "doctest.h"

#include <cstring>
#include <string>

#include "core/controlmap.h"

// Customizable controls: names, the stored text and the defaults.

using namespace berryreader::core;

TEST_CASE("every input and action has a stable name that reads back")
{
    for (int i = 0; i < kControlInputCount; ++i) {
        const ControlInput input = static_cast<ControlInput>(i);
        ControlInput back = kControlInputCount;
        REQUIRE(std::strlen(controlInputName(input)) > 0);
        CHECK(controlInputFromName(controlInputName(input), &back));
        CHECK(back == input);
    }
    for (int i = 0; i < kReaderActionCount; ++i) {
        const ReaderAction action = static_cast<ReaderAction>(i);
        ReaderAction back = ReaderActionToggleChrome;
        REQUIRE(std::strlen(readerActionName(action)) > 0);
        CHECK(readerActionFromName(readerActionName(action), &back));
        CHECK(back == action);
    }
    CHECK(std::string(controlInputName(ControlTapCentre)) == "tapCentre");
    CHECK(std::string(readerActionName(ReaderActionNextChapter)) == "nextChapter");
}

TEST_CASE("unknown or out-of-range names are refused")
{
    ControlInput input = ControlSpace;
    ReaderAction action = ReaderActionNone;
    CHECK_FALSE(controlInputFromName("", &input));
    CHECK_FALSE(controlInputFromName("Space", &input));
    CHECK_FALSE(controlInputFromName("space ", &input));
    CHECK(input == ControlSpace);
    CHECK_FALSE(readerActionFromName("next", &action));
    CHECK_FALSE(readerActionFromName("", &action));
    CHECK(action == ReaderActionNone);
    CHECK(std::string(controlInputName(kControlInputCount)) == "");
    CHECK(std::string(controlInputName(static_cast<ControlInput>(-1))) == "");
    CHECK(std::string(readerActionName(static_cast<ReaderAction>(kReaderActionCount))) == "");
    CHECK(std::string(readerActionName(static_cast<ReaderAction>(-1))) == "");
}

TEST_CASE("a new map has the default actions")
{
    ControlMap map;
    CHECK(map.isDefault());
    for (int i = 0; i < kControlInputCount; ++i) {
        const ControlInput input = static_cast<ControlInput>(i);
        CHECK(map.actionFor(input) == defaultActionFor(input));
    }
    CHECK(map.actionFor(kControlInputCount) == ReaderActionNone);
    CHECK(map.toText() ==
          "space=nextPage,shiftSpace=prevPage,volumeUp=prevPage,volumeDown=nextPage,"
          "tapLeft=prevPage,tapCentre=toggleChrome,tapRight=nextPage,swipeLeft=nextPage,swipeRight=prevPage");
}

TEST_CASE("set changes one input and refuses bad values")
{
    ControlMap map;
    CHECK(map.set(ControlVolumeUp, ReaderActionPrevChapter));
    CHECK(map.set(ControlTapCentre, ReaderActionNextChapter));
    CHECK(map.actionFor(ControlVolumeUp) == ReaderActionPrevChapter);
    CHECK(map.actionFor(ControlTapCentre) == ReaderActionNextChapter);
    CHECK(map.actionFor(ControlVolumeDown) == ReaderActionNext);
    CHECK_FALSE(map.isDefault());
    CHECK(map != ControlMap());

    const ControlMap before = map;
    CHECK_FALSE(map.set(kControlInputCount, ReaderActionNext));
    CHECK_FALSE(map.set(static_cast<ControlInput>(-1), ReaderActionNext));
    CHECK_FALSE(map.set(ControlSpace, static_cast<ReaderAction>(kReaderActionCount)));
    CHECK_FALSE(map.set(ControlSpace, static_cast<ReaderAction>(-1)));
    CHECK(map == before);

    // Back to the default value: the map is the default again.
    map.set(ControlVolumeUp, ReaderActionPrev);
    map.set(ControlTapCentre, ReaderActionToggleChrome);
    CHECK(map.isDefault());
}

TEST_CASE("the stored text round-trips")
{
    ControlMap map;
    map.set(ControlSpace, ReaderActionNextChapter);
    map.set(ControlShiftSpace, ReaderActionPrevChapter);
    map.set(ControlVolumeUp, ReaderActionNone);
    map.set(ControlTapCentre, ReaderActionNone);
    const ControlMap back = ControlMap::fromText(map.toText());
    CHECK(back == map);
    CHECK(back.actionFor(ControlSpace) == ReaderActionNextChapter);
}

TEST_CASE("damaged stored text keeps the default for what it cannot read")
{
    CHECK(ControlMap::fromText("").isDefault());
    CHECK(ControlMap::fromText(",,,").isDefault());
    CHECK(ControlMap::fromText("garbage").isDefault());
    CHECK(ControlMap::fromText("space=").isDefault());
    CHECK(ControlMap::fromText("=nextChapter").isDefault());
    CHECK(ControlMap::fromText("space=jump,volumeUp=nextPage=x").isDefault());
    CHECK(ControlMap::fromText("keyboardSwipe=nextPage").isDefault());

    // Known pairs are applied, the rest keeps its default; the last pair for an input wins.
    const ControlMap partial = ControlMap::fromText("tapCentre=nextChapter,bogus,space=none,space=prevChapter,");
    CHECK(partial.actionFor(ControlTapCentre) == ReaderActionNextChapter);
    CHECK(partial.actionFor(ControlSpace) == ReaderActionPrevChapter);
    CHECK(partial.actionFor(ControlVolumeDown) == ReaderActionNext);

    // Over the size limit: ignored as a whole, even when it starts with a valid pair.
    std::string huge = "tapCentre=nextChapter,";
    huge.append(kMaxControlTextBytes, 'x');
    CHECK(ControlMap::fromText(huge).isDefault());
    std::string limit = "tapCentre=nextChapter,";
    limit.append(kMaxControlTextBytes - limit.size(), ',');
    CHECK(limit.size() == kMaxControlTextBytes);
    CHECK(ControlMap::fromText(limit).actionFor(ControlTapCentre) == ReaderActionNextChapter);
}

TEST_CASE("only page moves repeat while a key is held")
{
    CHECK(actionRepeats(ReaderActionPrev));
    CHECK(actionRepeats(ReaderActionNext));
    CHECK_FALSE(actionRepeats(ReaderActionNone));
    CHECK_FALSE(actionRepeats(ReaderActionPrevChapter));
    CHECK_FALSE(actionRepeats(ReaderActionNextChapter));
    CHECK_FALSE(actionRepeats(ReaderActionToggleChrome));
}

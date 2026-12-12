#include "doctest.h"

#include <cstring>

#include "core/inputmap.h"

using namespace berryreader::core;

TEST_CASE("Space goes forward, Shift+Space backward, other keys do nothing")
{
    CHECK(actionForKey(kKeySpace, false) == ReaderActionNext);
    CHECK(actionForKey(kKeySpace, true) == ReaderActionPrev);
    CHECK(actionForKey(65, false) == ReaderActionNone);
    CHECK(actionForKey(0, true) == ReaderActionNone);
}

TEST_CASE("volume up goes back, volume down goes forward")
{
    CHECK(actionForVolume(true) == ReaderActionPrev);
    CHECK(actionForVolume(false) == ReaderActionNext);
}

TEST_CASE("tap zones are the outer 30 percent, the centre toggles the chrome")
{
    CHECK(actionForTapZone(0, 1000) == ReaderActionPrev);
    CHECK(actionForTapZone(299, 1000) == ReaderActionPrev);
    CHECK(actionForTapZone(300, 1000) == ReaderActionToggleChrome);
    CHECK(actionForTapZone(500, 1000) == ReaderActionToggleChrome);
    CHECK(actionForTapZone(700, 1000) == ReaderActionToggleChrome);
    CHECK(actionForTapZone(701, 1000) == ReaderActionNext);
    CHECK(actionForTapZone(1000, 1000) == ReaderActionNext);
}

TEST_CASE("tap zones reject a bad width or position")
{
    CHECK(actionForTapZone(10, 0) == ReaderActionNone);
    CHECK(actionForTapZone(10, -5) == ReaderActionNone);
    CHECK(actionForTapZone(-1, 1000) == ReaderActionNone);
    CHECK(actionForTapZone(1001, 1000) == ReaderActionNone);
}

TEST_CASE("a short touch with little movement is a tap")
{
    PointerResult r = classifyPointer(900, 400, 905, 410, 120, 1000);
    CHECK(r.kind == PointerTap);
    CHECK(r.action == ReaderActionNext);

    r = classifyPointer(50, 400, 50, 400, 0, 1000);
    CHECK(r.kind == PointerTap);
    CHECK(r.action == ReaderActionPrev);

    // A tap in the centre shows or hides the chrome.
    r = classifyPointer(500, 400, 500, 400, 100, 1000);
    CHECK(r.kind == PointerTap);
    CHECK(r.action == ReaderActionToggleChrome);
}

TEST_CASE("a long press or a bad duration is not a tap")
{
    CHECK(classifyPointer(900, 400, 900, 400, kTapMaxMs, 1000).kind == PointerTap);
    CHECK(classifyPointer(900, 400, 900, 400, kTapMaxMs + 1, 1000).kind == PointerNone);
    CHECK(classifyPointer(900, 400, 900, 400, -1, 1000).kind == PointerNone);
}

TEST_CASE("a horizontal swipe left goes forward, right goes backward")
{
    PointerResult r = classifyPointer(800, 400, 500, 420, 200, 1000);
    CHECK(r.kind == PointerSwipe);
    CHECK(r.action == ReaderActionNext);

    r = classifyPointer(200, 400, 600, 380, 200, 1000);
    CHECK(r.kind == PointerSwipe);
    CHECK(r.action == ReaderActionPrev);
}

TEST_CASE("short, vertical or diagonal moves are drags, not swipes")
{
    // Too short for a swipe and too long for a tap.
    CHECK(classifyPointer(500, 400, 560, 400, 100, 1000).kind == PointerNone);
    // Vertical scroll.
    CHECK(classifyPointer(500, 100, 500, 800, 100, 1000).kind == PointerNone);
    // Diagonal: dx is not more than twice dy.
    CHECK(classifyPointer(500, 100, 700, 250, 100, 1000).kind == PointerNone);
    // Exactly the minimum, clearly horizontal.
    CHECK(classifyPointer(500, 400, 500 + kSwipeMinPx, 400, 100, 1000).kind == PointerSwipe);
    CHECK(classifyPointer(500, 400, 500 + kSwipeMinPx - 1, 400, 100, 1000).kind == PointerNone);
}

TEST_CASE("input is captured only on top, without a dialog and without a focused field")
{
    CHECK(isInputCaptured(true, false, false));
    CHECK_FALSE(isInputCaptured(false, false, false));
    CHECK_FALSE(isInputCaptured(true, true, false));
    CHECK_FALSE(isInputCaptured(true, false, true));
    CHECK_FALSE(isInputCaptured(false, true, true));
}

TEST_CASE("input sources have log names")
{
    CHECK(std::strcmp(inputSourceName(InputSourceSpace), "space") == 0);
    CHECK(std::strcmp(inputSourceName(InputSourceVolumeUp), "volumeUp") == 0);
    CHECK(std::strcmp(inputSourceName(InputSourceVolumeDown), "volumeDown") == 0);
    CHECK(std::strcmp(inputSourceName(InputSourceTap), "tap") == 0);
    CHECK(std::strcmp(inputSourceName(InputSourceSwipe), "swipe") == 0);
    CHECK(std::strcmp(inputSourceName(static_cast<InputSource>(99)), "unknown") == 0);
}

TEST_CASE("keys, volume keys and tap zones name their remappable input")
{
    ControlInput input = ControlTapCentre;
    CHECK(controlForKey(kKeySpace, false, &input));
    CHECK(input == ControlSpace);
    CHECK(controlForKey(kKeySpace, true, &input));
    CHECK(input == ControlShiftSpace);
    input = ControlTapCentre;
    CHECK_FALSE(controlForKey(65, false, &input));
    CHECK(input == ControlTapCentre); // untouched

    CHECK(controlForVolume(true) == ControlVolumeUp);
    CHECK(controlForVolume(false) == ControlVolumeDown);

    CHECK(controlForTapZone(0, 1000, &input));
    CHECK(input == ControlTapLeft);
    CHECK(controlForTapZone(300, 1000, &input));
    CHECK(input == ControlTapCentre);
    CHECK(controlForTapZone(700, 1000, &input));
    CHECK(input == ControlTapCentre);
    CHECK(controlForTapZone(701, 1000, &input));
    CHECK(input == ControlTapRight);
    input = ControlSpace;
    CHECK_FALSE(controlForTapZone(10, 0, &input));
    CHECK_FALSE(controlForTapZone(-1, 1000, &input));
    CHECK_FALSE(controlForTapZone(1001, 1000, &input));
    CHECK(input == ControlSpace); // untouched
}

TEST_CASE("the default actions are the built-in mapping")
{
    CHECK(defaultActionFor(ControlSpace) == ReaderActionNext);
    CHECK(defaultActionFor(ControlShiftSpace) == ReaderActionPrev);
    CHECK(defaultActionFor(ControlVolumeUp) == ReaderActionPrev);
    CHECK(defaultActionFor(ControlVolumeDown) == ReaderActionNext);
    CHECK(defaultActionFor(ControlTapLeft) == ReaderActionPrev);
    CHECK(defaultActionFor(ControlTapCentre) == ReaderActionToggleChrome);
    CHECK(defaultActionFor(ControlTapRight) == ReaderActionNext);
    CHECK(defaultActionFor(ControlSwipeLeft) == ReaderActionNext);
    CHECK(defaultActionFor(ControlSwipeRight) == ReaderActionPrev);
    CHECK(defaultActionFor(kControlInputCount) == ReaderActionNone);
}

TEST_CASE("a touch reports which input it was")
{
    PointerResult r = classifyPointer(500, 400, 505, 400, 100, 1000);
    CHECK(r.kind == PointerTap);
    CHECK(r.hasControl);
    CHECK(r.control == ControlTapCentre);

    r = classifyPointer(20, 400, 20, 400, 100, 1000);
    CHECK(r.control == ControlTapLeft);
    r = classifyPointer(980, 400, 980, 400, 100, 1000);
    CHECK(r.control == ControlTapRight);

    // A tap without a usable width is still a tap, but no input.
    r = classifyPointer(20, 400, 20, 400, 100, 0);
    CHECK(r.kind == PointerTap);
    CHECK_FALSE(r.hasControl);
    CHECK(r.action == ReaderActionNone);

    r = classifyPointer(800, 400, 500, 400, 100, 1000);
    CHECK(r.kind == PointerSwipe);
    CHECK(r.hasControl);
    CHECK(r.control == ControlSwipeLeft);
    r = classifyPointer(200, 400, 600, 400, 100, 1000);
    CHECK(r.control == ControlSwipeRight);

    // A drag is neither.
    r = classifyPointer(500, 100, 500, 800, 100, 1000);
    CHECK(r.kind == PointerNone);
    CHECK_FALSE(r.hasControl);
}

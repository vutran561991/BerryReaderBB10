#include "inputmap.h"

namespace berryreader {
namespace core {

PointerResult::PointerResult()
    : kind(PointerNone), hasControl(false), control(ControlSpace), action(ReaderActionNone)
{
}

ReaderAction defaultActionFor(ControlInput input)
{
    switch (input) {
    case ControlSpace:
    case ControlVolumeDown:
    case ControlTapRight:
    case ControlSwipeLeft:
        return ReaderActionNext;
    case ControlShiftSpace:
    case ControlVolumeUp:
    case ControlTapLeft:
    case ControlSwipeRight:
        return ReaderActionPrev;
    case ControlTapCentre:
        // A centre tap shows or hides the native reader chrome.
        return ReaderActionToggleChrome;
    case kControlInputCount:
        break;
    }
    return ReaderActionNone;
}

bool controlForKey(int keyCode, bool shift, ControlInput *input)
{
    if (keyCode != kKeySpace) {
        return false;
    }
    *input = shift ? ControlShiftSpace : ControlSpace;
    return true;
}

ControlInput controlForVolume(bool up)
{
    return up ? ControlVolumeUp : ControlVolumeDown;
}

bool controlForTapZone(int x, int width, ControlInput *input)
{
    if (width <= 0 || x < 0 || x > width) {
        return false;
    }
    const long long zone = static_cast<long long>(width) * kTapZonePercent / 100;
    if (x < zone) {
        *input = ControlTapLeft;
    } else if (x > width - zone) {
        *input = ControlTapRight;
    } else {
        *input = ControlTapCentre;
    }
    return true;
}

ReaderAction actionForKey(int keyCode, bool shift)
{
    ControlInput input = ControlSpace;
    return controlForKey(keyCode, shift, &input) ? defaultActionFor(input) : ReaderActionNone;
}

ReaderAction actionForVolume(bool up)
{
    return defaultActionFor(controlForVolume(up));
}

ReaderAction actionForTapZone(int x, int width)
{
    ControlInput input = ControlSpace;
    return controlForTapZone(x, width, &input) ? defaultActionFor(input) : ReaderActionNone;
}

PointerResult classifyPointer(int downX, int downY, int upX, int upY, long long durationMs, int width)
{
    PointerResult result;
    const int dx = upX - downX;
    const int dy = upY - downY;
    const int adx = dx < 0 ? -dx : dx;
    const int ady = dy < 0 ? -dy : dy;

    if (adx <= kTapSlopPx && ady <= kTapSlopPx) {
        if (durationMs >= 0 && durationMs <= kTapMaxMs) {
            result.kind = PointerTap;
            result.hasControl = controlForTapZone(upX, width, &result.control);
        }
    } else if (adx >= kSwipeMinPx && adx > 2 * ady) {
        // A swipe must be mostly horizontal; anything else is a scroll the page handles.
        result.kind = PointerSwipe;
        result.hasControl = true;
        result.control = dx < 0 ? ControlSwipeLeft : ControlSwipeRight;
    }
    result.action = result.hasControl ? defaultActionFor(result.control) : ReaderActionNone;
    return result;
}

bool isInputCaptured(bool readerOnTop, bool dialogOpen, bool fieldFocused)
{
    return readerOnTop && !dialogOpen && !fieldFocused;
}

const char *inputSourceName(InputSource source)
{
    switch (source) {
    case InputSourceSpace: return "space";
    case InputSourceVolumeUp: return "volumeUp";
    case InputSourceVolumeDown: return "volumeDown";
    case InputSourceTap: return "tap";
    case InputSourceSwipe: return "swipe";
    }
    return "unknown";
}

} // namespace core
} // namespace berryreader

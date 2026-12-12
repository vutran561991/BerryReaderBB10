#include "availability.h"

namespace berryreader {
namespace core {

Availability evaluateAvailability(bool exists, bool readable, unsigned long long storedSize,
                                  unsigned long long currentSize)
{
    if (!exists || !readable) {
        return kUnavailableMissing;
    }
    return currentSize == storedSize ? kAvailable : kUnavailableChanged;
}

bool isAvailable(Availability availability)
{
    return availability == kAvailable;
}

DisplayState displayStateFor(BookState state, Availability availability)
{
    if (!isAvailable(availability)) {
        return kDisplayNotAvailable;
    }
    switch (state) {
    case kBookReady: return kDisplayReady;
    case kBookQueued: return kDisplayQueued;
    case kBookProcessing: return kDisplayProcessing;
    case kBookPaused: return kDisplayPaused;
    case kBookFailed: return kDisplayFailed;
    }
    return kDisplayFailed;
}

bool isOpenable(BookState state, Availability availability, bool activeGenerationValid)
{
    return state == kBookReady && isAvailable(availability) && activeGenerationValid;
}

TapAction tapActionFor(DisplayState display)
{
    switch (display) {
    case kDisplayReady: return kTapOpen;
    case kDisplayNotAvailable: return kTapAskDelete;
    default: return kTapMessage;
    }
}

bool mayStartJob(Availability availability)
{
    return isAvailable(availability);
}

bool mayAutoDelete(Availability availability)
{
    (void)availability;  // never, whatever was found: deleting needs the user's confirmation
    return false;
}

} // namespace core
} // namespace berryreader

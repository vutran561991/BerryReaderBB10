#include "bookstate.h"

namespace berryreader {
namespace core {

const char *bookStateName(BookState state)
{
    switch (state) {
    case kBookQueued: return "QUEUED";
    case kBookProcessing: return "PROCESSING";
    case kBookReady: return "READY";
    case kBookPaused: return "PAUSED";
    case kBookFailed: return "FAILED";
    }
    return "FAILED";
}

BookState parseBookState(const std::string &name, bool *known)
{
    static const BookState all[] = { kBookQueued, kBookProcessing, kBookReady, kBookPaused,
                                     kBookFailed };
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        if (name == bookStateName(all[i])) {
            if (known) {
                *known = true;
            }
            return all[i];
        }
    }
    if (known) {
        *known = false;
    }
    return kBookFailed;
}

} // namespace core
} // namespace berryreader

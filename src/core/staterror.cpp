#include "staterror.h"

namespace berryreader {
namespace core {

StateError parseStateError(const std::string &code)
{
    if (code.empty()) {
        return kStateErrorNone;
    }
    if (code == "interrupted") {
        return kStateErrorInterrupted;
    }
    if (code == "cancelled") {
        return kStateErrorCancelled;
    }
    if (code == "invalid_book" || code == "no_content") {
        return kStateErrorInvalidBook;
    }
    if (code == "drm" || code == "password") {
        return kStateErrorProtected;
    }
    if (code == "too_large") {
        return kStateErrorTooLarge;
    }
    if (code == "unpack_failed") {
        return kStateErrorUnpack;
    }
    if (code == "database_failed") {
        return kStateErrorDatabase;
    }
    if (code == "move_failed" || code == "move failed") {
        return kStateErrorMove;
    }
    return kStateErrorUnknown;
}

ImportError importErrorForStateError(StateError error)
{
    switch (error) {
    case kStateErrorInvalidBook:
        return kImportErrorInvalidBook;
    case kStateErrorProtected:
        return kImportErrorProtected;
    case kStateErrorTooLarge:
        return kImportErrorTooLarge;
    case kStateErrorUnpack:
        return kImportErrorUnpack;
    case kStateErrorDatabase:
        return kImportErrorDatabase;
    case kStateErrorMove:
        return kImportErrorMove;
    case kStateErrorNone:
    case kStateErrorInterrupted:
    case kStateErrorCancelled:
    case kStateErrorUnknown:
        break;
    }
    return kImportErrorNone;
}

} // namespace core
} // namespace berryreader

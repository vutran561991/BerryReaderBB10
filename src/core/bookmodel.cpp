#include "bookmodel.h"

namespace berryreader {
namespace core {

ParseError parseErrorForZip(ZipError error)
{
    switch (error) {
    case kZipOk:
        return kParseOk;
    case kZipErrorDrm:
        return kParseErrorDrm;
    case kZipErrorEncrypted:
        return kParseErrorPassword;
    case kZipErrorTooManyEntries:
    case kZipErrorTotalTooLarge:
    case kZipErrorEntryTooLarge:
    case kZipErrorRatio:
        return kParseErrorTooLarge;
    case kZipErrorOpen:
    case kZipErrorUnsafePath:
    case kZipErrorDuplicate:
    case kZipErrorSpecialFile:
    case kZipErrorUnsupportedMethod:
    case kZipErrorCorrupt:
        return kParseErrorInvalid;
    case kZipErrorWrite:
        return kParseErrorUnpack;
    case kZipErrorCancelled:
        return kParseErrorCancelled;
    case kZipErrorThread:
        return kParseErrorThread;
    }
    return kParseErrorInvalid;
}

const char *parseErrorName(ParseError error)
{
    switch (error) {
    case kParseOk: return "ok";
    case kParseErrorInvalid: return "invalid_book";
    case kParseErrorNoContent: return "no_content";
    case kParseErrorDrm: return "drm";
    case kParseErrorPassword: return "password";
    case kParseErrorTooLarge: return "too_large";
    case kParseErrorUnpack: return "unpack_failed";
    case kParseErrorCancelled: return "cancelled";
    case kParseErrorThread: return "ui_thread";
    }
    return "unknown";
}

} // namespace core
} // namespace berryreader

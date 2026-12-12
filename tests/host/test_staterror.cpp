#include "doctest.h"

#include <string>

#include "core/bookmodel.h"
#include "core/importpolicy.h"
#include "core/staterror.h"

using namespace berryreader::core;

TEST_CASE("an empty state_error code means nothing went wrong")
{
    CHECK(parseStateError("") == kStateErrorNone);
}

TEST_CASE("every parse error name that can be stored is classified")
{
    CHECK(parseStateError(parseErrorName(kParseErrorInvalid)) == kStateErrorInvalidBook);
    CHECK(parseStateError(parseErrorName(kParseErrorNoContent)) == kStateErrorInvalidBook);
    CHECK(parseStateError(parseErrorName(kParseErrorDrm)) == kStateErrorProtected);
    CHECK(parseStateError(parseErrorName(kParseErrorPassword)) == kStateErrorProtected);
    CHECK(parseStateError(parseErrorName(kParseErrorTooLarge)) == kStateErrorTooLarge);
    CHECK(parseStateError(parseErrorName(kParseErrorUnpack)) == kStateErrorUnpack);
    CHECK(parseStateError(parseErrorName(kParseErrorCancelled)) == kStateErrorCancelled);
}

TEST_CASE("the import error names that are stored are classified")
{
    CHECK(parseStateError(importErrorName(kImportErrorDatabase)) == kStateErrorDatabase);
    CHECK(parseStateError(importErrorName(kImportErrorMove)) == kStateErrorMove);
    // Older versions wrote this literal text before the stable name existed.
    CHECK(parseStateError("move failed") == kStateErrorMove);
    CHECK(parseStateError("interrupted") == kStateErrorInterrupted);
}

TEST_CASE("an unknown code is never mistaken for success")
{
    CHECK(parseStateError("ui_thread") == kStateErrorUnknown);
    CHECK(parseStateError("something new") == kStateErrorUnknown);
    CHECK(parseStateError("DRM") == kStateErrorUnknown); // codes are exact
}

TEST_CASE("kinds with a user text map to an import error, the others to none")
{
    CHECK(importErrorForStateError(kStateErrorInvalidBook) == kImportErrorInvalidBook);
    CHECK(importErrorForStateError(kStateErrorProtected) == kImportErrorProtected);
    CHECK(importErrorForStateError(kStateErrorTooLarge) == kImportErrorTooLarge);
    CHECK(importErrorForStateError(kStateErrorUnpack) == kImportErrorUnpack);
    CHECK(importErrorForStateError(kStateErrorDatabase) == kImportErrorDatabase);
    CHECK(importErrorForStateError(kStateErrorMove) == kImportErrorMove);
    CHECK(importErrorForStateError(kStateErrorNone) == kImportErrorNone);
    CHECK(importErrorForStateError(kStateErrorInterrupted) == kImportErrorNone);
    CHECK(importErrorForStateError(kStateErrorCancelled) == kImportErrorNone);
    CHECK(importErrorForStateError(kStateErrorUnknown) == kImportErrorNone);
}

#ifndef BERRYREADER_CORE_STATEERROR_H
#define BERRYREADER_CORE_STATEERROR_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

#include "importpolicy.h"

namespace berryreader {
namespace core {

/**
 * Why a book is FAILED, as the user-facing kinds. The database
 * keeps a stable English code in `books.state_error` (never translated text);
 * the platform turns a StateError into a translated sentence.
 */
enum StateError {
    kStateErrorNone,         ///< Empty code: nothing went wrong.
    kStateErrorInterrupted,  ///< The app stopped while the book was being processed.
    kStateErrorCancelled,    ///< A cancelled import whose row could not be removed.
    kStateErrorInvalidBook,  ///< Damaged or not a valid book, or no readable content.
    kStateErrorProtected,    ///< DRM or a password.
    kStateErrorTooLarge,     ///< A safety limit was exceeded.
    kStateErrorUnpack,       ///< The book's files could not be written.
    kStateErrorDatabase,     ///< The library database could not be updated.
    kStateErrorMove,         ///< The original could not be stored in the library.
    kStateErrorUnknown       ///< Any code this version does not know (a newer or older build wrote it).
};

/**
 * Classifies a `books.state_error` code: the names of core::parseErrorName and
 * core::importErrorName that can be stored, plus "interrupted". The legacy text "move failed"
 * (written by older versions) counts as kStateErrorMove. An empty code is kStateErrorNone; anything else
 * unknown is kStateErrorUnknown, so an unexpected value never hides a failure.
 */
StateError parseStateError(const std::string &code);

/**
 * The ImportError whose user text describes `error`, for the kinds that have one
 * (invalid book, protected, too large, unpack, database, move). kImportErrorNone for the rest,
 * which the platform words itself.
 */
ImportError importErrorForStateError(StateError error);

} // namespace core
} // namespace berryreader

#endif

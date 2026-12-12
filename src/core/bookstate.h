#ifndef BERRYREADER_CORE_BOOKSTATE_H
#define BERRYREADER_CORE_BOOKSTATE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

namespace berryreader {
namespace core {

/**
 * Content processing state of a book. In this scope an import goes
 * QUEUED -> PROCESSING -> READY or FAILED; PAUSED exists in the model but nothing sets it yet.
 * Never treat "imported" as "readable": only READY books open.
 */
enum BookState {
    kBookQueued,
    kBookProcessing,
    kBookReady,
    kBookPaused,
    kBookFailed
};

/** Name stored in the database: "QUEUED", "PROCESSING", "READY", "PAUSED" or "FAILED". */
const char *bookStateName(BookState state);

/**
 * Parses a stored name. An unknown or empty name gives kBookFailed (the safe choice: the
 * book is not opened) and `*known` (when not null) is set to false.
 */
BookState parseBookState(const std::string &name, bool *known);

} // namespace core
} // namespace berryreader

#endif

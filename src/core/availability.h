#ifndef BERRYREADER_CORE_AVAILABILITY_H
#define BERRYREADER_CORE_AVAILABILITY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// A book file lives in the user's folder, so it can vanish (SD card removed, file
// deleted by another app). Availability is computed at runtime from what the platform observed (file
// present, readable, size) and is never stored. A missing file never deletes anything.

#include "bookstate.h"

namespace berryreader {
namespace core {

/** What the runtime check of a book file found. */
enum Availability {
    kAvailable,            ///< Present, readable, the size matches the registered size.
    kUnavailableMissing,   ///< Missing or unreadable (SD removed, deleted outside the app).
    kUnavailableChanged    ///< Present but its size differs: a changed file, to be rescanned.
};

/**
 * Classifies one file. `storedSize` is the registered size, `currentSize` the one just observed
 * (ignored when the file is missing or unreadable).
 */
Availability evaluateAvailability(bool exists, bool readable, unsigned long long storedSize,
                                  unsigned long long currentSize);

/** True only for kAvailable. */
bool isAvailable(Availability availability);

/** What the library shows for a book. */
enum DisplayState {
    kDisplayReady,         ///< Normal cover.
    kDisplayQueued,        ///< Greyed, no spinner.
    kDisplayProcessing,    ///< Greyed, spinner.
    kDisplayPaused,        ///< Greyed, no spinner.
    kDisplayFailed,        ///< Greyed, failure reason.
    kDisplayNotAvailable   ///< Greyed, "not available": wins over every book state.
};

/** The display state of a book from its stored state and its availability. */
DisplayState displayStateFor(BookState state, Availability availability);

/**
 * Openable = READY AND available AND the active generation is valid (digest and structural
 * check done by the platform). Anything else is refused by the reader.
 */
bool isOpenable(BookState state, Availability availability, bool activeGenerationValid);

/** What a tap on a book does. */
enum TapAction {
    kTapOpen,       ///< Open the reader.
    kTapMessage,    ///< Show a short message (queued, building, paused, failed).
    kTapAskDelete   ///< Ask "delete?": Yes deletes the book's data, No keeps everything.
};

/** The tap action for a display state. */
TapAction tapActionFor(DisplayState display);

/**
 * True when the queue may start a job for a book: only when its file is available. An unavailable
 * book is skipped without FAILED and keeps its place.
 */
bool mayStartJob(Availability availability);

/**
 * Whether a missing file may delete the book's data by itself. Always false: only the user's
 * confirmed delete does.
 */
bool mayAutoDelete(Availability availability);

} // namespace core
} // namespace berryreader

#endif

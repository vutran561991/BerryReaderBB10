#ifndef BERRYREADER_CORE_INPUTMAP_H
#define BERRYREADER_CORE_INPUTMAP_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

namespace berryreader {
namespace core {

/** What the reader should do for one input. Stored by name (controlmap), never by number. */
enum ReaderAction {
    ReaderActionNone = 0,     ///< The input means nothing to the reader; it is not consumed.
    ReaderActionPrev,         ///< Previous page, or scroll back by 90% of the viewport.
    ReaderActionNext,         ///< Next page, or scroll forward by 90% of the viewport.
    ReaderActionPrevChapter,  ///< Top of the previous chapter.
    ReaderActionNextChapter,  ///< Top of the next chapter.
    ReaderActionToggleChrome  ///< Chrome on/off: native title bar and action bar overlay.
};

/** Number of ReaderAction values (for range checks). */
const int kReaderActionCount = 6;

/** Where an input came from; used by the gate (key repeat) and for log lines. */
enum InputSource {
    InputSourceSpace = 1,
    InputSourceVolumeUp,
    InputSourceVolumeDown,
    InputSourceTap,
    InputSourceSwipe
};

/**
 * One input the user can give an action to (controlmap). The values are array indexes;
 * storage uses the names (controlInputName), so the order may grow but never be renumbered.
 */
enum ControlInput {
    ControlSpace = 0,
    ControlShiftSpace,
    ControlVolumeUp,
    ControlVolumeDown,
    ControlTapLeft,
    ControlTapCentre,
    ControlTapRight,
    ControlSwipeLeft,   ///< The finger moves to the left.
    ControlSwipeRight,  ///< The finger moves to the right.
    kControlInputCount
};

/** Key code of the Space key as delivered by Cascades (`KeyEvent::key`). */
const int kKeySpace = 32;

/** Tap zones: the outer 30% of the width on each side; the centre is the third zone. */
const int kTapZonePercent = 30;
/** A touch that moves less than this many pixels is a tap. */
const int kTapSlopPx = 24;
/** A touch longer than this many milliseconds is a press, not a tap. */
const int kTapMaxMs = 500;
/** A horizontal move of at least this many pixels is a swipe. */
const int kSwipeMinPx = 120;

/**
 * Action of an input before the user changed anything: the default mapping (Space and Volume Down
 * forward, Shift+Space and Volume Up back, left tap zone back, right zone forward, centre
 * tap shows or hides the chrome, a swipe to the left forward, to the right back). Out
 * of range gives none.
 */
ReaderAction defaultActionFor(ControlInput input);

/** Space is ControlSpace, Shift+Space ControlShiftSpace; false (input untouched) for other keys. */
bool controlForKey(int keyCode, bool shift, ControlInput *input);

/** ControlVolumeUp or ControlVolumeDown. */
ControlInput controlForVolume(bool up);

/**
 * Tap zone for a horizontal position: left, centre or right. False (input untouched) when
 * `width` is not positive or `x` is outside 0..width.
 */
bool controlForTapZone(int x, int width, ControlInput *input);

/** Default action of a key: defaultActionFor(controlForKey(...)); other keys are ignored. */
ReaderAction actionForKey(int keyCode, bool shift);

/** Default action of a volume key: Volume Up goes back, Volume Down forward. */
ReaderAction actionForVolume(bool up);

/** Default action of a tap zone: left previous, right next, centre toggles the chrome, bad geometry none. */
ReaderAction actionForTapZone(int x, int width);

/** What a finished touch turned out to be. */
enum PointerKind {
    PointerNone = 0, ///< Neither: a drag, a long press or a vertical move (the page scrolls itself).
    PointerTap,
    PointerSwipe
};

/** Result of classifyPointer. */
struct PointerResult {
    PointerResult();

    PointerKind kind;
    bool hasControl;      ///< `control` is valid (a tap in a zone, or a swipe).
    ControlInput control; ///< Which remappable input it was.
    ReaderAction action;  ///< Default action of `control`; none without a control.
};

/**
 * Classifies a touch from its down and up positions and its duration. A short touch with
 * little movement is a tap in one of the three zones (controlForTapZone). A mostly horizontal
 * move of at least kSwipeMinPx is a swipe to the left or to the right.
 */
PointerResult classifyPointer(int downX, int downY, int upX, int upY, long long durationMs, int width);

/**
 * Whether the reader may take input now: its page is the top page, no dialog is open and
 * no text field has focus.
 */
bool isInputCaptured(bool readerOnTop, bool dialogOpen, bool fieldFocused);

/** Short name for log lines: "space", "volumeUp", ... */
const char *inputSourceName(InputSource source);

} // namespace core
} // namespace berryreader

#endif

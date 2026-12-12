#ifndef BERRYREADER_CORE_INPUTGATE_H
#define BERRYREADER_CORE_INPUTGATE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <set>

namespace berryreader {
namespace core {

/** Smallest time between two accepted inputs (also stops a doubled event), in ms. */
const long long kInputMinGapMs = 150;
/** Time between accepted moves while a key stays held (auto-repeat), in ms. */
const long long kInputRepeatMs = 400;

/**
 * Throttle for reader input: one press gives one move. A new press is accepted when at
 * least `minGap` ms passed since the last accepted input; the repeats of a key that is
 * still held (a press without a release in between) only every `repeat` ms. Time is a
 * caller-supplied millisecond counter (any epoch), so tests need no clock. If the counter
 * goes backwards the input is accepted rather than blocked for good.
 */
class InputGate
{
public:
    explicit InputGate(long long minGap = kInputMinGapMs, long long repeat = kInputRepeatMs);

    /** A key went down (or repeated). Returns true when it should move the reader. */
    bool press(int source, long long nowMs);
    /**
     * True while `source` is held: it was pressed and not released since. The next press of a
     * held source is an auto-repeat (only page moves repeat, core::actionRepeats).
     */
    bool isHeld(int source) const;
    /** The key went up: its next press counts as a new press. */
    void release(int source);
    /** An input without a held state (volume short press, tap): press followed by release. */
    bool tap(int source, long long nowMs);
    /** Forgets held keys and the last time (reader left the top, dialog opened). */
    void reset();

private:
    long long m_minGap;
    long long m_repeat;
    long long m_last;
    bool m_hasLast;
    std::set<int> m_down;
};

} // namespace core
} // namespace berryreader

#endif

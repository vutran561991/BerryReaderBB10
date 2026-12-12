#ifndef BERRYREADER_CORE_INPUTCOALESCER_H
#define BERRYREADER_CORE_INPUTCOALESCER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Coalescing of the reader's input before it reaches the worker thread.
//
// Continuous input (finger drag, an animated scroll) is merged: consecutive scroll deltas add up
// into one, so a burst of touch moves costs one scroll and one frame instead of one per event.
// Discrete input (a page turn from Space, Shift+Space, a volume key, a tap or a swipe) is never
// merged and never reordered: every accepted step is delivered once, in arrival order. A scroll
// is not merged across a step either, so "scroll, turn page, scroll" stays three commands.
// Everything is bounded: the queue holds at most kMaxQueuedInputCommands commands.

#include <cstddef>
#include <deque>

namespace berryreader {
namespace core {

/** What an input command does. */
enum InputCommandKind {
    kInputScroll = 0,  ///< Scroll by `value` pixels (positive = towards the end).
    kInputStep = 1     ///< One discrete page step: `value` < 0 backwards, otherwise forwards.
};

/** One command after coalescing. */
struct InputCommand {
    InputCommand() : kind(kInputScroll), value(0), receivedMs(-1) {}
    InputCommand(int k, int v) : kind(k), value(v), receivedMs(-1) {}
    InputCommand(int k, int v, long long received) : kind(k), value(v), receivedMs(received) {}

    int kind;   ///< An InputCommandKind.
    int value;
    /** When the (oldest merged) input was received, -1 when unknown; includes the queue wait. */
    long long receivedMs;
};

/** Most commands waiting at once. A held key repeating faster than the worker answers hits it. */
const std::size_t kMaxQueuedInputCommands = 16;

/** One merged scroll never exceeds this many pixels either way. */
const int kMaxMergedScrollPx = 20000;

/**
 * FIFO of input commands that merges neighbouring scrolls. Single threaded (the UI thread owns
 * it); the platform side pops one command at a time and sends it to the worker.
 */
class InputCoalescer
{
public:
    InputCoalescer();

    /**
     * Adds a scroll delta. It merges into the newest command when that is a scroll (a merged
     * delta that cancels to zero removes the command); otherwise it becomes a new command.
     * @return false when the queue is full and the delta could not be merged (it is dropped:
     *         a lost scroll delta only shortens a gesture)
     */
    bool pushScroll(int deltaPx, long long receivedMs = -1);

    /**
     * Adds a discrete step; it is never merged. Steps with a zero direction go forwards.
     * @return false when the queue is full: the step is refused and counted, so the caller
     *         can tell the user input was too fast rather than silently losing it
     */
    bool pushStep(int dir, long long receivedMs = -1);

    /** Takes the oldest command. @return false when empty */
    bool pop(InputCommand *out);

    /**
     * Puts a command taken by pop() back at the front, for a retry when the worker refused it.
     * Order is kept; the count never exceeds what it was before the pop.
     */
    void pushFront(const InputCommand &cmd);

    bool empty() const { return m_queue.empty(); }
    std::size_t size() const { return m_queue.size(); }
    /** Drops every waiting command (the page was closed or the book switched). */
    void clear();

    /** Scroll deltas merged into an earlier command. */
    unsigned long mergedScrolls() const { return m_mergedScrolls; }
    /** Steps accepted and delivered or waiting. */
    unsigned long acceptedSteps() const { return m_acceptedSteps; }
    /** Steps refused because the queue was full. */
    unsigned long rejectedSteps() const { return m_rejectedSteps; }
    /** Scroll deltas dropped because the queue was full. */
    unsigned long droppedScrolls() const { return m_droppedScrolls; }

private:
    std::deque<InputCommand> m_queue;
    unsigned long m_mergedScrolls;
    unsigned long m_acceptedSteps;
    unsigned long m_rejectedSteps;
    unsigned long m_droppedScrolls;
};

/** Default length of a scroll-step animation. */
const int kScrollAnimationMs = 140;

/** At most this many animations exist at a time: a new one supersedes the running one. */
const int kMaxQueuedAnimations = 1;

/**
 * One eased scroll of a given distance, advanced by an external clock (a UI timer that runs
 * only while an animation is active, so a static page has no frame loop). Starting a new
 * animation while one runs cancels the old one at once and continues towards the sum of what is
 * left and the new distance, so no step is lost and no animation queue grows.
 */
class ScrollAnimation
{
public:
    ScrollAnimation();

    /**
     * Starts an animation, or supersedes the running one.
     * @param distancePx signed distance to add
     * @param nowMs      monotonic time in milliseconds
     * @param durationMs length of the animation (clamped to 16..1000)
     * @return 1 when a running animation was cancelled, otherwise 0
     */
    int start(int distancePx, long nowMs, int durationMs = kScrollAnimationMs);

    /**
     * Pixels to scroll since the last call. The values of one animation add up to exactly its
     * distance. 0 when idle.
     */
    int advance(long nowMs);

    /** Stops and returns the distance still left (the caller may apply it at once). */
    int finish();

    /** Stops without applying the rest. */
    void cancel();

    bool active() const { return m_active; }
    /** Distance not yet delivered. */
    int remainingPx() const { return m_active ? m_totalPx - m_appliedPx : 0; }
    /** Animations cancelled by a newer one since construction. */
    unsigned long supersededCount() const { return m_superseded; }

private:
    bool m_active;
    long m_startMs;
    int m_durationMs;
    int m_totalPx;
    int m_appliedPx;
    unsigned long m_superseded;
};

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_FRAMESTATE_H
#define BERRYREADER_CORE_FRAMESTATE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// What the reader may say about a frame depends on whether the
// surface really SHOWS it, not on whether the engine painted it or the backend accepted it. A
// paused surface "accepts" a frame and shows it only on resume; a failed present shows nothing.
//  - FrameVisibility keeps the three states apart for the page the viewport holds;
//  - InputLatencyTracker ties an `input_to_visible_ms` sample to the exact input and to the frame
//    that answered it.

#include <cstddef>
#include <deque>

namespace berryreader {
namespace core {

/** What IRenderSurface::presentFrame() achieved. */
enum PresentOutcome {
    kPresentFailed = 0,   ///< Nothing was shown (no frame, not attached, a draw error).
    kPresentWaiting = 1,  ///< Accepted, but the surface is paused: shown on resume, not yet.
    kPresentShown = 2     ///< The frame is on the display now.
};

/**
 * Visibility of the page the viewport holds (UI thread). A frame that arrives is "due" for its
 * commit (anchor, `ready`, `moved`, position saving, latency sample) and is committed only once
 * the page is visible.
 */
class FrameVisibility
{
public:
    FrameVisibility();

    /** A new session (book opened, switched or closed): nothing is held, shown or due. */
    void reset();

    /**
     * A frame arrived from the engine. `damaged` means it carries new pixels (the page held
     * before is no longer what the engine wants shown); an unchanged frame keeps the visibility
     * of the page already held. The commit of a frame that was still due is superseded.
     * @return true when an earlier frame was still due and is now superseded (never committed)
     */
    bool frameArrived(bool damaged);

    /** The held pixels were handed to the surface. */
    void presented(PresentOutcome outcome);

    /** The surface showed the waiting frame later (resume, window attached). */
    void shownLater();

    /** The display lost the page (control detached, surface re-created): it must be shown again. */
    void displayLost();

    /** The held page is on the display. */
    bool shown() const { return m_shown; }
    /** The held pixels sit in a paused surface and appear on resume. */
    bool waiting() const { return m_waiting; }
    /** The held page is neither shown nor waiting: the pixels must be handed over again. */
    bool needsPresent() const { return m_held && !m_shown && !m_waiting; }
    /** A frame arrived, the page is visible and the frame has not been committed yet. */
    bool commitDue() const { return m_due && m_shown; }
    /** A frame arrived and is waiting for the page to become visible. */
    bool commitPending() const { return m_due; }
    /** The commit was done. */
    void committed() { m_due = false; }

    /** Frames superseded while they were due (never committed, never reported as seen). */
    unsigned long supersededCount() const { return m_superseded; }

private:
    bool m_held;       ///< A frame arrived since reset().
    bool m_shown;
    bool m_waiting;
    bool m_due;
    unsigned long m_superseded;
};

/**
 * Which render surface holds the pixels of the page, besides the copy the engine sent (UI thread).
 * One full frame is enough: once a surface has accepted the pixels the copy is dropped, and the
 * page is presented again from that surface. When no surface holds it either (buffer released,
 * another backend, a new page), the engine has to send the page again.
 */
class FrameHolder
{
public:
    FrameHolder() : m_surface(0) {}

    /** New pixels, a new session or a detached display: no surface holds the page. */
    void clear() { m_surface = 0; }

    /**
     * `surface` was asked to present the page and answered `outcome`.
     * @return true when the surface holds the pixels now, so the engine's copy can be dropped
     */
    bool presented(const void *surface, PresentOutcome outcome);

    /** `surface` freed its frame buffer. */
    void released(const void *surface);

    /** The buffer of `surface` is the page: it can present it again without new pixels. */
    bool heldBy(const void *surface) const { return surface != 0 && surface == m_surface; }

private:
    const void *m_surface;
};

/**
 * True when a surface buffer may be freed without losing the page: the display shows it, so it
 * has its own copy. A waiting or failed page exists only in the buffer.
 */
bool canReleaseFrame(const FrameVisibility &visibility);

/** Most inputs tracked at once: the same bound as the input queue. */
const std::size_t kMaxTrackedInputs = 16;

/**
 * Matches `input_to_visible_ms` samples to inputs. An input is registered when it is sent to the
 * worker with the time it was RECEIVED (so the wait in the coalescer queue is part of the
 * sample); a sample completes only when the frame answering that very input is visible.
 */
class InputLatencyTracker
{
public:
    InputLatencyTracker();

    void clear();

    /** `tag` (> 0) was sent for an input received at `receivedMs` (< 0: no sample wanted). */
    void sent(int tag, long long receivedMs);

    /**
     * The frame answering `tag` is visible at `nowMs`.
     * @return milliseconds from receipt to now, or -1 when `tag` is 0, unknown, already completed,
     *         abandoned or has no receipt time (another command's or a stale frame)
     */
    long long visible(int tag, long long nowMs);

    /** The frame answering `tag` will never be shown (superseded): no sample, ever. */
    void abandon(int tag);

    std::size_t tracked() const { return m_entries.size(); }
    /** Inputs forgotten because more than kMaxTrackedInputs were in flight. */
    unsigned long evictedCount() const { return m_evicted; }

private:
    struct Entry {
        int tag;
        long long receivedMs;
    };
    std::deque<Entry> m_entries;
    unsigned long m_evicted;
};

} // namespace core
} // namespace berryreader

#endif

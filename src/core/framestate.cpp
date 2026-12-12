#include "framestate.h"

namespace berryreader {
namespace core {

FrameVisibility::FrameVisibility()
    : m_held(false), m_shown(false), m_waiting(false), m_due(false), m_superseded(0)
{
}

void FrameVisibility::reset()
{
    m_held = false;
    m_shown = false;
    m_waiting = false;
    m_due = false;
}

bool FrameVisibility::frameArrived(bool damaged)
{
    const bool supersedes = m_due;
    if (supersedes) {
        ++m_superseded;
    }
    if (damaged || !m_held) {
        // New pixels replace the held page: it is not on the display until they are presented.
        m_shown = false;
        m_waiting = false;
    }
    m_held = true;
    m_due = true;
    return supersedes;
}

void FrameVisibility::presented(PresentOutcome outcome)
{
    m_shown = (outcome == kPresentShown);
    m_waiting = (outcome == kPresentWaiting);
}

void FrameVisibility::shownLater()
{
    if (m_waiting) {
        m_waiting = false;
        m_shown = true;
    }
}

void FrameVisibility::displayLost()
{
    m_shown = false;
    m_waiting = false;
}

bool FrameHolder::presented(const void *surface, PresentOutcome outcome)
{
    m_surface = outcome == kPresentFailed ? 0 : surface;
    return m_surface != 0;
}

void FrameHolder::released(const void *surface)
{
    if (surface == m_surface) {
        m_surface = 0;
    }
}

bool canReleaseFrame(const FrameVisibility &visibility)
{
    return visibility.shown();
}

InputLatencyTracker::InputLatencyTracker() : m_evicted(0) {}

void InputLatencyTracker::clear()
{
    m_entries.clear();
}

void InputLatencyTracker::sent(int tag, long long receivedMs)
{
    if (tag <= 0) {
        return;
    }
    if (m_entries.size() >= kMaxTrackedInputs) {
        m_entries.pop_front();
        ++m_evicted;
    }
    Entry e;
    e.tag = tag;
    e.receivedMs = receivedMs;
    m_entries.push_back(e);
}

long long InputLatencyTracker::visible(int tag, long long nowMs)
{
    if (tag <= 0) {
        return -1;
    }
    for (std::deque<Entry>::iterator it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->tag == tag) {
            const long long received = it->receivedMs;
            m_entries.erase(it);
            if (received < 0 || nowMs < received) {
                return -1;
            }
            return nowMs - received;
        }
    }
    return -1;
}

void InputLatencyTracker::abandon(int tag)
{
    for (std::deque<Entry>::iterator it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->tag == tag) {
            m_entries.erase(it);
            return;
        }
    }
}

} // namespace core
} // namespace berryreader

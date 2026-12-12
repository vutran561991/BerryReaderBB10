#include "inputcoalescer.h"

namespace berryreader {
namespace core {

InputCoalescer::InputCoalescer()
    : m_mergedScrolls(0)
    , m_acceptedSteps(0)
    , m_rejectedSteps(0)
    , m_droppedScrolls(0)
{
}

bool InputCoalescer::pushScroll(int deltaPx, long long receivedMs)
{
    if (deltaPx == 0) {
        return true;
    }
    if (!m_queue.empty() && m_queue.back().kind == kInputScroll) {
        long sum = static_cast<long>(m_queue.back().value) + deltaPx;
        if (sum > kMaxMergedScrollPx) {
            sum = kMaxMergedScrollPx;
        } else if (sum < -kMaxMergedScrollPx) {
            sum = -kMaxMergedScrollPx;
        }
        ++m_mergedScrolls;
        if (sum == 0) {
            m_queue.pop_back();
        } else {
            m_queue.back().value = static_cast<int>(sum);
            // The merged command keeps the OLDEST receipt: its wait is the longest one.
            if (m_queue.back().receivedMs < 0 ||
                (receivedMs >= 0 && receivedMs < m_queue.back().receivedMs)) {
                m_queue.back().receivedMs = receivedMs;
            }
        }
        return true;
    }
    if (m_queue.size() >= kMaxQueuedInputCommands) {
        ++m_droppedScrolls;
        return false;
    }
    int clamped = deltaPx;
    if (clamped > kMaxMergedScrollPx) {
        clamped = kMaxMergedScrollPx;
    } else if (clamped < -kMaxMergedScrollPx) {
        clamped = -kMaxMergedScrollPx;
    }
    m_queue.push_back(InputCommand(kInputScroll, clamped, receivedMs));
    return true;
}

bool InputCoalescer::pushStep(int dir, long long receivedMs)
{
    if (m_queue.size() >= kMaxQueuedInputCommands) {
        ++m_rejectedSteps;
        return false;
    }
    m_queue.push_back(InputCommand(kInputStep, dir < 0 ? -1 : 1, receivedMs));
    ++m_acceptedSteps;
    return true;
}

bool InputCoalescer::pop(InputCommand *out)
{
    if (m_queue.empty()) {
        return false;
    }
    if (out) {
        *out = m_queue.front();
    }
    m_queue.pop_front();
    return true;
}

void InputCoalescer::pushFront(const InputCommand &cmd)
{
    m_queue.push_front(cmd);
}

void InputCoalescer::clear()
{
    m_queue.clear();
}

ScrollAnimation::ScrollAnimation()
    : m_active(false)
    , m_startMs(0)
    , m_durationMs(kScrollAnimationMs)
    , m_totalPx(0)
    , m_appliedPx(0)
    , m_superseded(0)
{
}

int ScrollAnimation::start(int distancePx, long nowMs, int durationMs)
{
    if (durationMs < 16) {
        durationMs = 16;
    } else if (durationMs > 1000) {
        durationMs = 1000;
    }
    int cancelled = 0;
    int carried = 0;
    if (m_active) {
        // The old animation ends here; its undelivered distance moves into the new one, so the
        // reader still lands exactly where all the steps together lead.
        carried = m_totalPx - m_appliedPx;
        ++m_superseded;
        cancelled = 1;
    }
    m_totalPx = carried + distancePx;
    m_appliedPx = 0;
    m_startMs = nowMs;
    m_durationMs = durationMs;
    m_active = m_totalPx != 0;
    return cancelled;
}

int ScrollAnimation::advance(long nowMs)
{
    if (!m_active) {
        return 0;
    }
    long elapsed = nowMs - m_startMs;
    if (elapsed < 0) {
        elapsed = 0;
    }
    int target = m_totalPx;
    if (elapsed < m_durationMs) {
        // Ease-out quadratic in integer permille: fast start, soft landing.
        const long pm = (elapsed * 1000L) / m_durationMs;
        const long eased = 1000L - ((1000L - pm) * (1000L - pm)) / 1000L;
        target = static_cast<int>((static_cast<long long>(m_totalPx) * eased) / 1000LL);
    } else {
        m_active = false;
    }
    const int delta = target - m_appliedPx;
    m_appliedPx = target;
    return delta;
}

int ScrollAnimation::finish()
{
    const int rest = remainingPx();
    m_active = false;
    m_appliedPx = m_totalPx;
    return rest;
}

void ScrollAnimation::cancel()
{
    m_active = false;
    m_appliedPx = m_totalPx;
}

} // namespace core
} // namespace berryreader

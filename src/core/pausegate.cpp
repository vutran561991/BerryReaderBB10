#include "pausegate.h"

namespace berryreader {
namespace core {

PauseGate::PauseGate()
    : m_paused(false)
    , m_cancelled(false)
    , m_pauseCount(0)
{
}

void PauseGate::requestPause()
{
    if (m_cancelled || m_paused) {
        return;
    }
    m_paused = true;
    ++m_pauseCount;
}

void PauseGate::resume()
{
    if (m_cancelled) {
        return;
    }
    m_paused = false;
}

void PauseGate::cancel()
{
    m_cancelled = true;
    m_paused = false;
}

YieldAction PauseGate::poll() const
{
    if (m_cancelled) {
        return kYieldCancel;
    }
    return m_paused ? kYieldWait : kYieldContinue;
}

YieldGapTracker::YieldGapTracker()
    : m_running(false)
    , m_startUs(0)
    , m_longestUs(0)
    , m_count(0)
{
}

void YieldGapTracker::reset()
{
    m_running = false;
    m_startUs = 0;
    m_longestUs = 0;
    m_count = 0;
}

void YieldGapTracker::closeGap(long long nowUs)
{
    if (m_running && nowUs >= m_startUs && nowUs - m_startUs > m_longestUs) {
        m_longestUs = nowUs - m_startUs;
    }
}

void YieldGapTracker::onYield(long long nowUs)
{
    ++m_count;
    closeGap(nowUs);
    m_running = true;
    m_startUs = nowUs;
}

void YieldGapTracker::onWaitBegin(long long nowUs)
{
    ++m_count;
    closeGap(nowUs);
    m_running = false;
}

void YieldGapTracker::onWaitEnd(long long nowUs)
{
    m_running = true;
    m_startUs = nowUs;
}

} // namespace core
} // namespace berryreader

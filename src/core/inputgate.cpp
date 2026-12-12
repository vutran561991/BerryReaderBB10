#include "inputgate.h"

namespace berryreader {
namespace core {

InputGate::InputGate(long long minGap, long long repeat)
    : m_minGap(minGap), m_repeat(repeat), m_last(0), m_hasLast(false)
{
}

bool InputGate::press(int source, long long nowMs)
{
    const bool held = m_down.count(source) != 0;
    m_down.insert(source);
    const long long need = held ? m_repeat : m_minGap;
    if (m_hasLast && nowMs >= m_last && nowMs - m_last < need) {
        return false;
    }
    m_last = nowMs;
    m_hasLast = true;
    return true;
}

bool InputGate::isHeld(int source) const
{
    return m_down.count(source) != 0;
}

void InputGate::release(int source)
{
    m_down.erase(source);
}

bool InputGate::tap(int source, long long nowMs)
{
    const bool accepted = press(source, nowMs);
    release(source);
    return accepted;
}

void InputGate::reset()
{
    m_down.clear();
    m_hasLast = false;
}

} // namespace core
} // namespace berryreader

#include "searchrun.h"

#include <limits.h>

namespace berryreader {
namespace core {

SearchRun::SearchRun(int lastRun)
    : m_current(lastRun < 0 ? 0 : lastRun)
    , m_active(false)
    , m_pending(0)
    , m_hasPending(false)
    , m_dispatched(0)
    , m_busy(false)
{
}

int SearchRun::next(int run)
{
    // Skip 0 on the wrap: it stands for "no run".
    return run >= INT_MAX ? 1 : run + 1;
}

int SearchRun::bump()
{
    m_current = next(m_current);
    return m_current;
}

int SearchRun::begin()
{
    const int run = bump();
    m_active = true;
    m_pending = run;
    m_hasPending = true;
    return run;
}

bool SearchRun::reject()
{
    const bool wasActive = m_active;
    bump();
    m_active = false;
    m_hasPending = false;
    return wasActive;
}

bool SearchRun::acceptResult(int run) const
{
    return m_active && run == m_current;
}

bool SearchRun::end(int run)
{
    if (!acceptResult(run)) {
        return false;
    }
    m_active = false;
    return true;
}

bool SearchRun::takePending(int *run)
{
    if (m_busy || !m_hasPending) {
        return false;
    }
    m_busy = true;
    m_dispatched = m_pending;
    m_hasPending = false;
    if (run) {
        *run = m_dispatched;
    }
    return true;
}

void SearchRun::workerFinished(int run)
{
    if (m_busy && run == m_dispatched) {
        m_busy = false;
    }
}

} // namespace core
} // namespace berryreader

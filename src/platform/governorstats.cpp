#include "governorstats.h"

#ifdef BR_DEVTOOLS

#include <QtCore/QMutexLocker>

GovernorStats &GovernorStats::instance()
{
    static GovernorStats stats;
    return stats;
}

void GovernorStats::publish(int slot, const GovernorSample &sample)
{
    if (slot < 0 || slot >= kSlots) {
        return;
    }
    QMutexLocker lock(&m_mutex);
    m_samples[slot] = sample;
    m_samples[slot].valid = true;
}

bool GovernorStats::read(int slot, GovernorSample *out) const
{
    if (slot < 0 || slot >= kSlots || !out) {
        return false;
    }
    QMutexLocker lock(&m_mutex);
    *out = m_samples[slot];
    return m_samples[slot].valid;
}

#endif // BR_DEVTOOLS

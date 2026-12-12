#include "governorprobe.h"

#ifdef BR_DEVTOOLS

#include <QtCore/QDebug>
#include <QtCore/QString>

#include <unistd.h>

#include "platform/governorcontrol.h"
#include "platform/governorstats.h"
#include "platform/perfprobe.h"

namespace {

const char *slotName(int slot)
{
    return slot == GovernorStats::kQueue ? "queue" : "scan";
}

} // namespace

GovernorProbe::GovernorProbe(PerfProbe *probe, QObject *parent)
    : QObject(parent)
    , m_probe(probe)
    , m_cores(1)
    , m_ticks(0)
{
    for (int i = 0; i < kSlots; ++i) {
        m_count[i] = 0;
        m_head[i] = 0;
    }
    const long cores = sysconf(_SC_NPROCESSORS_ONLN);
    m_cores = cores > 0 ? static_cast<int>(cores) : 1;
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(onTick()));
    m_timer.start(1000);
    qDebug("[gov] export started: cores=%d (figures: core_*_pm = 1/1000 of one core, dev_*_pm = that / cores)",
           m_cores);
}

void GovernorProbe::gauge(int slot, const char *name, long long value)
{
    if (m_probe) {
        m_probe->setNativeGauge(QString("gov.%1.%2").arg(QString::fromLatin1(slotName(slot)),
                                                         QString::fromLatin1(name)), value);
    }
}

long long GovernorProbe::permille(const Point &older, const Point &newer) const
{
    if (newer.wall <= older.wall) {
        return 0;
    }
    const unsigned long long cpu = newer.cpu >= older.cpu ? newer.cpu - older.cpu : 0;
    return static_cast<long long>(cpu * 1000ULL / (newer.wall - older.wall));
}

void GovernorProbe::onTick()
{
    ++m_ticks;
    const unsigned long long nowWall = GovernorControl::nowMicros();
    for (int slot = 0; slot < kSlots; ++slot) {
        sampleSlot(slot, nowWall);
    }
    if (m_probe) {
        const berryreader::core::GovernorInputs in = GovernorControl::instance().snapshot();
        m_probe->setNativeGauge(QString::fromLatin1("gov.cores"), m_cores);
        m_probe->setNativeGauge(QString::fromLatin1("gov.battery_pct"), in.batteryPercent);
        m_probe->setNativeGauge(QString::fromLatin1("gov.charging"), in.charging ? 1 : 0);
    }
}

void GovernorProbe::sampleSlot(int slot, unsigned long long nowWall)
{
    GovernorSample sample;
    if (!GovernorStats::instance().read(slot, &sample)) {
        return;   // this thread never published: nothing measured
    }
    Point now;
    now.cpu = sample.threadCpuMicros;
    now.wall = nowWall;
    m_ring[slot][m_head[slot]] = now;
    m_head[slot] = (m_head[slot] + 1) % kPoints;
    if (m_count[slot] < kPoints) {
        ++m_count[slot];
    }
    // Index of the sample `back` ticks ago (1 = previous tick).
    const int count = m_count[slot];
    long long core1 = -1;
    long long core30 = -1;
    if (count >= 2) {
        core1 = permille(m_ring[slot][(m_head[slot] + kPoints - 2) % kPoints], now);
    }
    if (count >= kPoints) {
        core30 = permille(m_ring[slot][m_head[slot] % kPoints], now);   // the oldest of the 31
    }
    if (core1 >= 0) {
        gauge(slot, "core_1s_pm", core1);
        gauge(slot, "dev_1s_pm", core1 / m_cores);
    }
    if (core30 >= 0) {
        gauge(slot, "core_30s_pm", core30);
        gauge(slot, "dev_30s_pm", core30 / m_cores);
    }
    gauge(slot, "ctx", sample.context);
    gauge(slot, "pause", sample.pauseReason);
    gauge(slot, "overshoot_n", static_cast<long long>(sample.overshootCount));
    gauge(slot, "overshoot_max_us", static_cast<long long>(sample.overshootMaxMicros));
    gauge(slot, "longest_us", static_cast<long long>(sample.longestSliceMicros));
    if (m_probe) {
        m_probe->setNativeGauge(QString::fromLatin1("gov.clock_wall_approx"), sample.wallApprox ? 1 : 0);
    }
    if (m_ticks % 10 == 0) {
        qDebug("[gov] %s core_1s_pm=%lld core_30s_pm=%lld dev_1s_pm=%lld cap_pct=%d ctx=%d pause=%d "
               "slices=%lu overshoot_n=%lu overshoot_last_us=%llu overshoot_max_us=%llu longest_us=%llu wall_approx=%d",
               slotName(slot), core1, core30, core1 >= 0 ? core1 / m_cores : -1, sample.capPercent,
               sample.context, sample.pauseReason, sample.slices, sample.overshootCount,
               sample.overshootLastMicros, sample.overshootMaxMicros, sample.longestSliceMicros,
               sample.wallApprox ? 1 : 0);
    }
}

#endif // BR_DEVTOOLS

#ifndef BERRYREADER_DEVTOOLS_GOVERNORPROBE_H
#define BERRYREADER_DEVTOOLS_GOVERNORPROBE_H

// The debug export of the resource governor. BR_DEVTOOLS builds only (this file
// is not part of a release build).
#ifdef BR_DEVTOOLS

#include <QtCore/QObject>
#include <QtCore/QTimer>

class PerfProbe;

/**
 * Samples the governed threads once a second (one QTimer, UI thread) and writes numbers into the
 * PerfProbe export (native gauges, so they appear in the self-test report) and into the debug log
 * (`[gov]` lines, every 10 s). Per governed thread ("queue" = the BBIF build, "scan" = scan and
 * hashing) and per window (1 s and 30 s, the last 31 samples are kept: bounded):
 *
 *  - gov.<t>.core_<w>_pm  = thread CPU time / wall time, in 1/1000 of ONE core (one-core duty cycle,
 *    the convention of the caps: 250 = 25% of one core);
 *  - gov.<t>.dev_<w>_pm   = the same figure divided by the runtime core count (whole-device share).
 *    The two are different names and never mixed in one figure;
 *  - gov.<t>.ctx, gov.<t>.pause (core::GovernorContext and core::PauseReason numbers),
 *    gov.<t>.overshoot_n / overshoot_max_us (slices longer than planned, never hidden) and
 *    gov.<t>.longest_us (the longest slice's CPU time);
 *  - gov.cores, gov.battery_pct, gov.charging, gov.clock_wall_approx (1 when the CPU clock is the
 *    wall-time fallback). Battery temperature is only in the `[gov] battery` log lines (never used).
 *
 * The CPU figure is the thread's raw CPU clock at its last publication (every slice and every wait),
 * so a single section that cannot be sliced shows up when it ends; its excess is in overshoot_*.
 * Nothing is measured until a thread has published; a 30 s figure appears only after 30 s of samples.
 */
class GovernorProbe : public QObject
{
    Q_OBJECT

public:
    explicit GovernorProbe(PerfProbe *probe, QObject *parent = 0);

private Q_SLOTS:
    void onTick();

private:
    enum { kWindow = 30, kPoints = kWindow + 1, kSlots = 2 };

    struct Point {
        Point() : cpu(0), wall(0) {}
        unsigned long long cpu;
        unsigned long long wall;
    };

    void sampleSlot(int slot, unsigned long long nowWall);
    void gauge(int slot, const char *name, long long value);
    long long permille(const Point &older, const Point &newer) const;

    PerfProbe *m_probe;
    QTimer m_timer;
    int m_cores;
    int m_ticks;
    Point m_ring[kSlots][kPoints];
    int m_count[kSlots];
    int m_head[kSlots];
};

#endif // BR_DEVTOOLS

#endif

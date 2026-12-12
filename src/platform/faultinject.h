#ifndef BERRYREADER_PLATFORM_FAULTINJECT_H
#define BERRYREADER_PLATFORM_FAULTINJECT_H

// Fault-injection hooks for the device self-tests. In a release build (no
// BR_DEVTOOLS) this header declares nothing: BR_FAULT(...) is the constant false and
// BR_FAULT_CRASHED() the constant false, so a hook costs nothing and no symbol is emitted (the
// release gate in scripts/build-win.sh fails on any FaultInjector symbol).

#ifdef BR_DEVTOOLS

#include <QtCore/QMutex>

#include "core/faultplan.h"

/**
 * The process-wide injector of the debug build. A self-test arms one fault point; the hook at that
 * point in the build, commit or activation path asks hit() and, when it answers true, makes the
 * step fail.
 *
 *  - Stop mode: a crash point sets "crashed", which turns ImportJob::removeTree into a no-op until
 *    clearCrashed(): like a killed process, no cleanup code runs after the point. An error point
 *    (disk full, unreadable source) does not set it, so the normal error path and its cleanup run.
 *  - Kill mode: the process ends at once (_exit), without flush or cleanup. Used by the marker-file
 *    flow of the "fault-commit" self-test; the next start verifies the recovery.
 *
 * Thread-safe (the build runs on another thread than the self-test). Never compiled into release.
 */
class FaultInjector
{
public:
    /** The process-wide injector. */
    static FaultInjector &instance();

    /** Arms `point` to fire on its (skip + 1)th hit in `mode`; clears an earlier "crashed". */
    void arm(berryreader::core::FaultPoint point, berryreader::core::FaultMode mode, int skip);
    /** Disarms and clears "crashed". Call before the self-test cleans up. */
    void reset();
    /** A hook asks here. True once, when the armed point reaches its turn (the process ends in kill mode). */
    bool hit(berryreader::core::FaultPoint point);
    /** True after a crash point fired (cleanup helpers must then do nothing). */
    bool crashed() const;
    /** True after the armed point fired (until arm() or reset()). */
    bool fired() const;

private:
    FaultInjector();
    FaultInjector(const FaultInjector &);
    FaultInjector &operator=(const FaultInjector &);

    mutable QMutex m_mutex;
    berryreader::core::FaultTrigger m_trigger;
    berryreader::core::FaultMode m_mode;
    bool m_crashed;
};

#define BR_FAULT(point) (FaultInjector::instance().hit(berryreader::core::point))
#define BR_FAULT_CRASHED() (FaultInjector::instance().crashed())

#else

#define BR_FAULT(point) (false)
#define BR_FAULT_CRASHED() (false)

#endif

#endif

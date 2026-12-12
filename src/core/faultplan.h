#ifndef BERRYREADER_CORE_FAULTPLAN_H
#define BERRYREADER_CORE_FAULTPLAN_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The rules of the fault-injection self-tests. Compiled into the host tests and
// the debug (BR_DEVTOOLS) build only, never into a release build (the release gate fails on it).
//
// A fault point is a named place in the build and commit path where a debug build can stop the work
// on purpose. Crash points simulate a killed process (no cleanup runs after them); error points
// simulate a failing environment (disk full, unreadable source) and leave the normal error path and
// its cleanup in charge. FaultTrigger is the "fire at the Nth time, once" rule; the platform wraps
// it in a mutex (src/platform/faultinject.h). This module also owns what must be true on disk and in
// the database after a crash and the next startup recovery, so the device self-test and the host
// tests check the same expectation.

#include <string>

#include "bookstate.h"
#include "durablecommit.h"

namespace berryreader {
namespace core {

/** A place where a fault can be injected, in execution order of the build. */
enum FaultPoint {
    kFaultNone = 0,
    // Error points: the environment fails, the normal error handling and cleanup run.
    kFaultNoFreeSpace,        ///< The free-space check sees no free bytes (disk full before the build).
    kFaultStagingWrite,       ///< A content write into staging fails (disk full while staging).
    kFaultSourceRead,         ///< Reading the book file fails after the conversion (SD card pulled).
    // Crash points: a killed process, nothing is cleaned up after them.
    kFaultCommitBeforeSync,   ///< Staging written, nothing synced.
    kFaultCommitBeforeRename, ///< Files and directories synced, staging not renamed.
    kFaultCommitAfterRename,  ///< Renamed into place, parent not synced, database not updated.
    kFaultBeforeDb,           ///< Generation in place and validated, database transaction not started.
    kFaultInDbTransaction,    ///< Inside the activation transaction, before COMMIT.
    kFaultPointCount
};

/** What a fault does when it fires. */
enum FaultMode {
    kFaultModeStop = 0,   ///< The step fails (simulated crash or error), the process goes on.
    kFaultModeKill        ///< The process ends at once without cleanup (a real kill).
};

/** Stable short name ("commit_before_sync", ...); "none" for kFaultNone, "?" for a bad value. */
const char *faultPointName(FaultPoint point);

/** Parses a name from faultPointName(); false (and `point` untouched) for anything else. */
bool faultPointFromName(const std::string &name, FaultPoint *point);

/** True for the five crash points (a killed process), false for the error points and kFaultNone. */
bool faultPointIsCrash(FaultPoint point);

/**
 * The commit point a crash point corresponds to, for core::expectedStateAfterKill. False for a
 * point that is not a crash point.
 */
bool faultPointToCommitPoint(FaultPoint point, CommitPoint *commit);

/**
 * "Fire at the Nth hit of one point, once." Not thread-safe: the platform locks around it.
 * arm(point, skip) fires on hit number skip + 1 of `point`; hits of other points never count.
 */
class FaultTrigger
{
public:
    FaultTrigger();

    /** Arms `point` to fire on its (skip + 1)th hit; replaces an earlier arming and clears fired(). */
    void arm(FaultPoint point, int skip);
    /** Disarms and clears fired(). */
    void reset();
    /** Registers one hit of `point`; true exactly once, when the armed point reaches its turn. */
    bool hit(FaultPoint point);

    bool armed() const { return m_armed; }
    /** True after the armed point fired (until arm() or reset()). */
    bool fired() const { return m_fired; }
    FaultPoint point() const { return m_point; }

private:
    FaultPoint m_point;
    int m_skip;
    bool m_armed;
    bool m_fired;
};

/** A request left for the next start: which point to kill at and which book layout to use. */
struct FaultMarker {
    FaultMarker() : point(kFaultNone), rebuild(false) {}
    FaultPoint point;
    bool rebuild;   ///< true: the book already has an active generation (a rebuild); false: first build.
};

/**
 * Parses the text of a marker file: "<point name>" or "<point name> rebuild" (also "first"),
 * surrounding white space ignored. Only crash points are accepted (a real kill is the point).
 */
bool parseFaultMarker(const std::string &text, FaultMarker *marker);

/** What disk and database must look like after a crash and the startup recovery. */
struct RecoveryExpectation {
    RecoveryExpectation()
        : bookState(kBookQueued), attemptsAfter(0), oldGenerationKept(false),
          newGenerationOnDisk(false), stagingOnDisk(false) {}

    BookState bookState;        ///< The interrupted book is QUEUED again (never READY without a generation).
    int attemptsAfter;          ///< attempts before + 1.
    bool oldGenerationKept;     ///< The previous active generation is still active and on disk.
    bool newGenerationOnDisk;   ///< The unreferenced new generation is removed: always false.
    bool stagingOnDisk;         ///< Orphan staging is removed: always false.
};

/**
 * The expectation after a crash at `point` (a crash point) and one startup recovery.
 * @param hadActiveGeneration the book was READY with an active generation before the rebuild
 * @param attemptsBefore      the stored attempt count before the interrupted run
 */
RecoveryExpectation expectedAfterRecovery(FaultPoint point, bool hadActiveGeneration,
                                          int attemptsBefore);

/** What is on disk right after the crash, before any recovery (same rule as expectedStateAfterKill). */
CrashState expectedStateAfterCrash(FaultPoint point);

} // namespace core
} // namespace berryreader

#endif

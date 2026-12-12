#ifndef BERRYREADER_CORE_DURABLECOMMIT_H
#define BERRYREADER_CORE_DURABLECOMMIT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Durable commit: the order in which a staged BBIF generation is made
// durable and moved into place. The platform (src/platform/durablefs.*) supplies the real fsync and
// rename calls; this module owns the order, the cancel rule, the fallback when a directory cannot
// be synced, the crash points and the free-space estimate, so all of it is host-testable.
//
// Order: fsync every file, fsync every directory of the staging tree, rename(staging, final), fsync
// the parent directory; only then does the caller update the database (generationcommit.h). A kill
// at any point leaves either the old generation active or a fully valid new one.
//
// Weaker guarantee: until the device proves otherwise, directory
// fsync is assumed NOT to work on the SD card (FAT/exFAT). The helper then still syncs files and
// keeps the order, but a power loss (not a process kill) shortly after the rename may lose it; the
// open-time validation and the startup sweep catch that case (active generation not on disk).

#include <string>

namespace berryreader {
namespace core {

/** One step of the durable commit, in execution order. */
enum DurableStep {
    kDurableSyncFiles = 0,        ///< fsync every file of the staging tree.
    kDurableSyncDirectories,      ///< fsync every directory of the staging tree.
    kDurableRename,               ///< rename(staging, final): the atomic switch.
    kDurableSyncParent            ///< fsync the parent of the final folder.
};

/** Stable short name for logs ("sync_files", "sync_directories", "rename", "sync_parent"). */
const char *durableStepName(DurableStep step);

/**
 * True when directory fsync may be relied on for `path`. False under a removable-media mount
 * ("/removable/", the SD card); true elsewhere (the runtime fallback of
 * IDurableOps still applies when the call fails).
 */
bool assumeDirectorySync(const std::string &path);

/** What a directory sync call did. */
enum DirSyncResult {
    kDirSyncDone,          ///< Synced.
    kDirSyncUnsupported,   ///< The file system does not support it (not an error: weaker guarantee).
    kDirSyncFailed         ///< A real I/O error.
};

/** The effects of one durable commit, supplied by the platform or by a test. */
class IDurableOps
{
public:
    virtual ~IDurableOps() {}

    /** True when the build was cancelled (checked before every step up to the rename). */
    virtual bool cancelled() = 0;
    /** fsync of every file in the staging tree. */
    virtual bool syncFiles() = 0;
    /** fsync of every directory in the staging tree (including the root of the tree). */
    virtual DirSyncResult syncDirectories() = 0;
    /** rename(staging, final). */
    virtual bool renameIntoPlace() = 0;
    /** fsync of the parent directory of the final folder. */
    virtual DirSyncResult syncParent() = 0;
};

/** How runDurableCommit() ended. */
enum DurableResult {
    kDurableOk,           ///< The generation is in place (possibly with the weaker guarantee).
    kDurableCancelled,    ///< Cancelled before the rename; nothing was moved.
    kDurableFailed        ///< A step failed; see failedStep.
};

/** Result of runDurableCommit(). */
struct DurableOutcome {
    DurableOutcome()
        : result(kDurableOk), failedStep(kDurableSyncFiles), stepsRun(0), weakerGuarantee(false) {}

    DurableResult result;
    DurableStep failedStep;   ///< The step that failed (kDurableFailed only).
    int stepsRun;             ///< Steps that were started (a skipped directory sync is not counted).
    bool weakerGuarantee;     ///< A directory sync was skipped or unsupported.
};

/**
 * Runs the steps in order. A cancel wins before sync_files, before sync_directories and before the
 * rename; after the rename the commit always finishes with the parent sync (the generation is
 * already in place, so a cancel is handled by the caller discarding it). With
 * `directorySyncSupported` false the two directory steps are skipped; a step that reports
 * kDirSyncUnsupported at run time is accepted and flagged the same way.
 */
DurableOutcome runDurableCommit(IDurableOps *ops, bool directorySyncSupported);

/** Where a kill (or a power loss) happens relative to the commit; used by tests and self-tests. */
enum CommitPoint {
    kPointBeforeSync = 0,   ///< Files written, nothing synced.
    kPointBeforeRename,     ///< Files and directories synced, staging not renamed.
    kPointAfterRename,      ///< Renamed, parent not synced yet.
    kPointBeforeDb          ///< Parent synced, the database still points at the old generation.
};

/** What is on disk and in the database after a kill at a CommitPoint. */
struct CrashState {
    CrashState() : stagingPresent(false), finalPresent(false), dbPointsToNew(false) {}

    bool stagingPresent;   ///< The staging folder still exists (orphan: removed at startup).
    bool finalPresent;     ///< The final generation folder exists (unreferenced: swept at startup).
    bool dbPointsToNew;    ///< Always false before the database update: the old generation is active.
};

/** The expected on-disk state after a kill at `point` (the database update never ran). */
CrashState expectedStateAfterKill(CommitPoint point);

/** Multiplier from the book file size to the estimated build size (staging, extraction, BBIF). */
const int kBuildSizeFactor = 3;   // [GUESS: confirm on the device]

/**
 * Estimated bytes a build needs for a book file of `bookFileBytes`: size times kBuildSizeFactor.
 * The caller adds the 20% margin through core::checkFreeSpace (importpolicy.h). Returns -1 for a
 * negative size and saturates instead of overflowing.
 */
long long estimateBuildBytes(long long bookFileBytes);

} // namespace core
} // namespace berryreader

#endif

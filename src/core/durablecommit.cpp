#include "durablecommit.h"

namespace berryreader {
namespace core {

const char *durableStepName(DurableStep step)
{
    switch (step) {
    case kDurableSyncFiles: return "sync_files";
    case kDurableSyncDirectories: return "sync_directories";
    case kDurableRename: return "rename";
    case kDurableSyncParent: return "sync_parent";
    }
    return "unknown";
}

bool assumeDirectorySync(const std::string &path)
{
    return path.find("/removable/") == std::string::npos;
}

namespace {

DurableOutcome failedAt(DurableOutcome outcome, DurableStep step)
{
    outcome.result = kDurableFailed;
    outcome.failedStep = step;
    return outcome;
}

} // namespace

DurableOutcome runDurableCommit(IDurableOps *ops, bool directorySyncSupported)
{
    DurableOutcome outcome;
    if (ops->cancelled()) {
        outcome.result = kDurableCancelled;
        return outcome;
    }
    ++outcome.stepsRun;
    if (!ops->syncFiles()) {
        return failedAt(outcome, kDurableSyncFiles);
    }

    if (ops->cancelled()) {
        outcome.result = kDurableCancelled;
        return outcome;
    }
    if (directorySyncSupported) {
        ++outcome.stepsRun;
        const DirSyncResult dirs = ops->syncDirectories();
        if (dirs == kDirSyncFailed) {
            return failedAt(outcome, kDurableSyncDirectories);
        }
        if (dirs == kDirSyncUnsupported) {
            outcome.weakerGuarantee = true;
        }
    } else {
        outcome.weakerGuarantee = true;
    }

    if (ops->cancelled()) {
        outcome.result = kDurableCancelled;
        return outcome;
    }
    ++outcome.stepsRun;
    if (!ops->renameIntoPlace()) {
        return failedAt(outcome, kDurableRename);
    }

    // Past the rename a cancel is no longer honoured here: the generation is already in place.
    if (directorySyncSupported) {
        ++outcome.stepsRun;
        const DirSyncResult parent = ops->syncParent();
        if (parent == kDirSyncFailed) {
            return failedAt(outcome, kDurableSyncParent);
        }
        if (parent == kDirSyncUnsupported) {
            outcome.weakerGuarantee = true;
        }
    }
    return outcome;
}

CrashState expectedStateAfterKill(CommitPoint point)
{
    CrashState state;
    switch (point) {
    case kPointBeforeSync:
    case kPointBeforeRename:
        state.stagingPresent = true;
        break;
    case kPointAfterRename:
    case kPointBeforeDb:
        state.finalPresent = true;
        break;
    }
    return state;
}

long long estimateBuildBytes(long long bookFileBytes)
{
    if (bookFileBytes < 0) {
        return -1;
    }
    const long long maxBytes = 0x7fffffffffffffffLL;
    if (bookFileBytes > maxBytes / kBuildSizeFactor) {
        return maxBytes;
    }
    return bookFileBytes * kBuildSizeFactor;
}

} // namespace core
} // namespace berryreader

// The durable commit order (fsync files, fsync directories, rename, fsync the
// parent, then the database), the weaker-guarantee fallback, the cancel rule, the crash points and
// the build-size estimate.
#include "doctest.h"

#include <set>
#include <string>
#include <vector>

#include "core/durablecommit.h"
#include "core/generationcommit.h"
#include "core/importpolicy.h"
#include "core/queuerecovery.h"

using namespace berryreader::core;

namespace {

/** Records every call in one shared log; each step can be made to fail or to cancel. */
class LogOps : public IDurableOps
{
public:
    explicit LogOps(std::vector<std::string> *log)
        : m_log(log), cancelAtCall(-1), cancelCalls(0), filesOk(true), renameOk(true),
          dirResult(kDirSyncDone), parentResult(kDirSyncDone) {}

    bool cancelled()
    {
        const bool c = (cancelAtCall >= 0 && cancelCalls == cancelAtCall);
        ++cancelCalls;
        m_log->push_back(c ? "cancelled:yes" : "cancelled:no");
        return c;
    }
    bool syncFiles() { m_log->push_back("sync_files"); return filesOk; }
    DirSyncResult syncDirectories() { m_log->push_back("sync_directories"); return dirResult; }
    bool renameIntoPlace() { m_log->push_back("rename"); return renameOk; }
    DirSyncResult syncParent() { m_log->push_back("sync_parent"); return parentResult; }

    int cancelAtCall;   ///< Index of the cancelled() call that answers yes (-1: never).
    int cancelCalls;
    bool filesOk;
    bool renameOk;
    DirSyncResult dirResult;
    DirSyncResult parentResult;

private:
    std::vector<std::string> *m_log;
};

std::vector<std::string> steps(const std::vector<std::string> &log)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < log.size(); ++i) {
        if (log[i].compare(0, 9, "cancelled") != 0) {
            out.push_back(log[i]);
        }
    }
    return out;
}

} // namespace

TEST_CASE("the durable commit runs files, directories, rename, parent in that order")
{
    std::vector<std::string> log;
    LogOps ops(&log);
    const DurableOutcome out = runDurableCommit(&ops, true);
    CHECK(out.result == kDurableOk);
    CHECK_FALSE(out.weakerGuarantee);
    CHECK(out.stepsRun == 4);
    const std::vector<std::string> s = steps(log);
    REQUIRE(s.size() == 4);
    CHECK(s[0] == "sync_files");
    CHECK(s[1] == "sync_directories");
    CHECK(s[2] == "rename");
    CHECK(s[3] == "sync_parent");
}

TEST_CASE("without directory sync the files are synced and renamed, and the guarantee is weaker")
{
    std::vector<std::string> log;
    LogOps ops(&log);
    const DurableOutcome out = runDurableCommit(&ops, false);
    CHECK(out.result == kDurableOk);
    CHECK(out.weakerGuarantee);
    CHECK(out.stepsRun == 2);
    const std::vector<std::string> s = steps(log);
    REQUIRE(s.size() == 2);
    CHECK(s[0] == "sync_files");
    CHECK(s[1] == "rename");
}

TEST_CASE("a directory sync that the file system rejects is accepted as the weaker guarantee")
{
    std::vector<std::string> log;
    LogOps ops(&log);
    ops.dirResult = kDirSyncUnsupported;
    DurableOutcome out = runDurableCommit(&ops, true);
    CHECK(out.result == kDurableOk);
    CHECK(out.weakerGuarantee);
    CHECK(steps(log).size() == 4);

    std::vector<std::string> log2;
    LogOps ops2(&log2);
    ops2.parentResult = kDirSyncUnsupported;
    out = runDurableCommit(&ops2, true);
    CHECK(out.result == kDurableOk);
    CHECK(out.weakerGuarantee);
}

TEST_CASE("a failing step stops the commit and names the step")
{
    std::vector<std::string> log;
    LogOps files(&log);
    files.filesOk = false;
    DurableOutcome out = runDurableCommit(&files, true);
    CHECK(out.result == kDurableFailed);
    CHECK(out.failedStep == kDurableSyncFiles);
    CHECK(steps(log).size() == 1);

    log.clear();
    LogOps dirs(&log);
    dirs.dirResult = kDirSyncFailed;
    out = runDurableCommit(&dirs, true);
    CHECK(out.result == kDurableFailed);
    CHECK(out.failedStep == kDurableSyncDirectories);
    CHECK(steps(log).size() == 2);   // the rename never ran

    log.clear();
    LogOps rn(&log);
    rn.renameOk = false;
    out = runDurableCommit(&rn, true);
    CHECK(out.result == kDurableFailed);
    CHECK(out.failedStep == kDurableRename);
    CHECK(steps(log).size() == 3);

    log.clear();
    LogOps parent(&log);
    parent.parentResult = kDirSyncFailed;
    out = runDurableCommit(&parent, true);
    CHECK(out.result == kDurableFailed);
    CHECK(out.failedStep == kDurableSyncParent);
}

TEST_CASE("a cancel before the rename wins; nothing is moved")
{
    for (int at = 0; at < 3; ++at) {
        std::vector<std::string> log;
        LogOps ops(&log);
        ops.cancelAtCall = at;
        const DurableOutcome out = runDurableCommit(&ops, true);
        CHECK(out.result == kDurableCancelled);
        for (size_t i = 0; i < log.size(); ++i) {
            CHECK(log[i] != "rename");
            CHECK(log[i] != "sync_parent");
        }
    }
}

TEST_CASE("after the rename the commit finishes with the parent sync")
{
    std::vector<std::string> log;
    LogOps ops(&log);
    ops.cancelAtCall = 3;   // a fourth cancelled() call would answer yes: it must never be made
    const DurableOutcome out = runDurableCommit(&ops, true);
    CHECK(out.result == kDurableOk);
    CHECK(ops.cancelCalls == 3);
    CHECK(steps(log).back() == "sync_parent");
}

TEST_CASE("durable step names are stable")
{
    CHECK(std::string(durableStepName(kDurableSyncFiles)) == "sync_files");
    CHECK(std::string(durableStepName(kDurableSyncDirectories)) == "sync_directories");
    CHECK(std::string(durableStepName(kDurableRename)) == "rename");
    CHECK(std::string(durableStepName(kDurableSyncParent)) == "sync_parent");
}

TEST_CASE("directory sync is not assumed on the SD card mount")
{
    CHECK_FALSE(assumeDirectorySync("/accounts/1000/removable/sdcard/BBIF/x"));
    CHECK(assumeDirectorySync("/accounts/1000/shared/documents/BerryReader/BBIF/x"));
    CHECK(assumeDirectorySync(""));
}

TEST_CASE("the on-disk state after a kill never has the database pointing at the new generation")
{
    CrashState s = expectedStateAfterKill(kPointBeforeSync);
    CHECK(s.stagingPresent);
    CHECK_FALSE(s.finalPresent);
    CHECK_FALSE(s.dbPointsToNew);

    s = expectedStateAfterKill(kPointBeforeRename);
    CHECK(s.stagingPresent);
    CHECK_FALSE(s.finalPresent);

    s = expectedStateAfterKill(kPointAfterRename);
    CHECK_FALSE(s.stagingPresent);
    CHECK(s.finalPresent);
    CHECK_FALSE(s.dbPointsToNew);

    s = expectedStateAfterKill(kPointBeforeDb);
    CHECK_FALSE(s.stagingPresent);
    CHECK(s.finalPresent);
    CHECK_FALSE(s.dbPointsToNew);
}

TEST_CASE("after a kill at any commit point the startup sweep leaves the old generation active")
{
    const std::string oldGen = "g1-0123456789abcdef";
    const std::string newGen = "g1-fedcba9876543210";
    const CommitPoint points[4] = {kPointBeforeSync, kPointBeforeRename, kPointAfterRename,
                                   kPointBeforeDb};
    for (int i = 0; i < 4; ++i) {
        const CrashState state = expectedStateAfterKill(points[i]);
        std::vector<std::string> onDisk;
        onDisk.push_back(oldGen);
        if (state.finalPresent) {
            onDisk.push_back(newGen);
        }
        const GenerationSweep sweep = planGenerationSweep(oldGen, onDisk,
                                                          std::set<std::string>(), false);
        CHECK_FALSE(sweep.blocked);
        // The old (still active) generation is never removed; an unreferenced new one is.
        for (size_t k = 0; k < sweep.toRemove.size(); ++k) {
            CHECK(sweep.toRemove[k] == newGen);
        }
        CHECK(sweep.toRemove.size() == (state.finalPresent ? 1u : 0u));
    }
}

TEST_CASE("the build size estimate is the file size times the factor, saturating")
{
    CHECK(estimateBuildBytes(0) == 0);
    CHECK(estimateBuildBytes(1000) == 1000 * kBuildSizeFactor);
    CHECK(estimateBuildBytes(-1) == -1);
    CHECK(estimateBuildBytes(0x7fffffffffffffffLL) == 0x7fffffffffffffffLL);
}

TEST_CASE("the free-space rule adds the 20 percent margin to the estimated build size")
{
    const long long estimate = estimateBuildBytes(10 * 1024 * 1024);
    CHECK(checkFreeSpace(estimate, estimate) == kSpaceTooLittle);               // no margin left
    CHECK(checkFreeSpace(estimate, estimate + estimate / 5 + 1) == kSpaceOk);   // size + 20%
    CHECK(checkFreeSpace(estimate, -1) == kSpaceUnknown);
}

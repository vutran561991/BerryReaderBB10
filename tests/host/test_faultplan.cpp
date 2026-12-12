// The fault points, the "Nth hit, once" trigger, the marker text and the
// expectations after a crash and the startup recovery.
#include "doctest.h"

#include <string>

#include "core/faultplan.h"

using namespace berryreader::core;

TEST_CASE("fault point names round trip and bad names are refused")
{
    for (int i = 0; i < kFaultPointCount; ++i) {
        const FaultPoint point = static_cast<FaultPoint>(i);
        FaultPoint back = kFaultCommitBeforeSync;
        CHECK(faultPointFromName(faultPointName(point), &back));
        CHECK(back == point);
    }
    FaultPoint untouched = kFaultBeforeDb;
    CHECK_FALSE(faultPointFromName("nope", &untouched));
    CHECK_FALSE(faultPointFromName("", &untouched));
    CHECK(untouched == kFaultBeforeDb);
    CHECK(std::string(faultPointName(static_cast<FaultPoint>(99))) == "?");
    CHECK(std::string(faultPointName(static_cast<FaultPoint>(-1))) == "?");
}

TEST_CASE("only the five commit-path points are crash points")
{
    CHECK_FALSE(faultPointIsCrash(kFaultNone));
    CHECK_FALSE(faultPointIsCrash(kFaultNoFreeSpace));
    CHECK_FALSE(faultPointIsCrash(kFaultStagingWrite));
    CHECK_FALSE(faultPointIsCrash(kFaultSourceRead));
    CHECK(faultPointIsCrash(kFaultCommitBeforeSync));
    CHECK(faultPointIsCrash(kFaultCommitBeforeRename));
    CHECK(faultPointIsCrash(kFaultCommitAfterRename));
    CHECK(faultPointIsCrash(kFaultBeforeDb));
    CHECK(faultPointIsCrash(kFaultInDbTransaction));
    CHECK_FALSE(faultPointIsCrash(kFaultPointCount));
}

TEST_CASE("crash points map to the commit points of the durable commit")
{
    CommitPoint commit = kPointBeforeDb;
    CHECK(faultPointToCommitPoint(kFaultCommitBeforeSync, &commit));
    CHECK(commit == kPointBeforeSync);
    CHECK(faultPointToCommitPoint(kFaultCommitBeforeRename, &commit));
    CHECK(commit == kPointBeforeRename);
    CHECK(faultPointToCommitPoint(kFaultCommitAfterRename, &commit));
    CHECK(commit == kPointAfterRename);
    CHECK(faultPointToCommitPoint(kFaultBeforeDb, &commit));
    CHECK(commit == kPointBeforeDb);
    commit = kPointBeforeSync;
    CHECK(faultPointToCommitPoint(kFaultInDbTransaction, &commit));
    CHECK(commit == kPointBeforeDb);
    commit = kPointAfterRename;
    CHECK_FALSE(faultPointToCommitPoint(kFaultStagingWrite, &commit));
    CHECK_FALSE(faultPointToCommitPoint(kFaultNone, &commit));
    CHECK(commit == kPointAfterRename);
}

TEST_CASE("a trigger fires once, on the chosen hit of the armed point only")
{
    FaultTrigger trigger;
    CHECK_FALSE(trigger.armed());
    CHECK_FALSE(trigger.hit(kFaultStagingWrite));   // never armed

    trigger.arm(kFaultStagingWrite, 2);
    CHECK(trigger.armed());
    CHECK(trigger.point() == kFaultStagingWrite);
    CHECK_FALSE(trigger.hit(kFaultSourceRead));     // other points never count
    CHECK_FALSE(trigger.hit(kFaultStagingWrite));   // hit 1
    CHECK_FALSE(trigger.hit(kFaultStagingWrite));   // hit 2
    CHECK_FALSE(trigger.fired());
    CHECK(trigger.hit(kFaultStagingWrite));         // hit 3 fires
    CHECK(trigger.fired());
    CHECK_FALSE(trigger.armed());
    CHECK_FALSE(trigger.hit(kFaultStagingWrite));   // once only
}

TEST_CASE("a trigger with skip 0 fires on the first hit; a negative skip counts as 0")
{
    FaultTrigger trigger;
    trigger.arm(kFaultBeforeDb, 0);
    CHECK(trigger.hit(kFaultBeforeDb));
    trigger.arm(kFaultBeforeDb, -5);
    CHECK_FALSE(trigger.fired());   // arm() clears the earlier result
    CHECK(trigger.hit(kFaultBeforeDb));
}

TEST_CASE("reset and arming kFaultNone disarm the trigger")
{
    FaultTrigger trigger;
    trigger.arm(kFaultBeforeDb, 0);
    trigger.reset();
    CHECK_FALSE(trigger.armed());
    CHECK_FALSE(trigger.hit(kFaultBeforeDb));
    trigger.arm(kFaultNone, 0);
    CHECK_FALSE(trigger.armed());
    CHECK_FALSE(trigger.hit(kFaultNone));
    trigger.arm(kFaultBeforeDb, 0);
    CHECK(trigger.hit(kFaultBeforeDb));
    trigger.reset();
    CHECK_FALSE(trigger.fired());
}

TEST_CASE("the marker text names a crash point and a book layout")
{
    FaultMarker marker;
    CHECK(parseFaultMarker("commit_after_rename", &marker));
    CHECK(marker.point == kFaultCommitAfterRename);
    CHECK_FALSE(marker.rebuild);

    CHECK(parseFaultMarker("  before_db   rebuild \r\n", &marker));
    CHECK(marker.point == kFaultBeforeDb);
    CHECK(marker.rebuild);

    CHECK(parseFaultMarker("in_db_transaction first", &marker));
    CHECK(marker.point == kFaultInDbTransaction);
    CHECK_FALSE(marker.rebuild);
}

TEST_CASE("a bad marker is refused and leaves the result alone")
{
    FaultMarker marker;
    marker.point = kFaultBeforeDb;
    marker.rebuild = true;
    CHECK_FALSE(parseFaultMarker("", &marker));
    CHECK_FALSE(parseFaultMarker("   ", &marker));
    CHECK_FALSE(parseFaultMarker("nonsense", &marker));
    CHECK_FALSE(parseFaultMarker("staging_write", &marker));        // an error point cannot kill
    CHECK_FALSE(parseFaultMarker("none", &marker));
    CHECK_FALSE(parseFaultMarker("before_db sideways", &marker));   // unknown layout
    CHECK(marker.point == kFaultBeforeDb);
    CHECK(marker.rebuild);
}

TEST_CASE("what is on disk right after a crash follows the commit point")
{
    CrashState state = expectedStateAfterCrash(kFaultCommitBeforeSync);
    CHECK(state.stagingPresent);
    CHECK_FALSE(state.finalPresent);
    state = expectedStateAfterCrash(kFaultCommitBeforeRename);
    CHECK(state.stagingPresent);
    CHECK_FALSE(state.finalPresent);
    state = expectedStateAfterCrash(kFaultCommitAfterRename);
    CHECK_FALSE(state.stagingPresent);
    CHECK(state.finalPresent);
    state = expectedStateAfterCrash(kFaultBeforeDb);
    CHECK(state.finalPresent);
    state = expectedStateAfterCrash(kFaultInDbTransaction);
    CHECK(state.finalPresent);
    CHECK_FALSE(state.dbPointsToNew);
    state = expectedStateAfterCrash(kFaultStagingWrite);   // not a crash point: nothing expected
    CHECK_FALSE(state.stagingPresent);
    CHECK_FALSE(state.finalPresent);
}

TEST_CASE("after a crash and the recovery the book is QUEUED, attempts + 1, nothing unreferenced stays")
{
    RecoveryExpectation e = expectedAfterRecovery(kFaultCommitAfterRename, true, 0);
    CHECK(e.bookState == kBookQueued);
    CHECK(e.attemptsAfter == 1);
    CHECK(e.oldGenerationKept);
    CHECK_FALSE(e.newGenerationOnDisk);
    CHECK_FALSE(e.stagingOnDisk);

    e = expectedAfterRecovery(kFaultCommitBeforeSync, false, 1);
    CHECK(e.attemptsAfter == 2);
    CHECK_FALSE(e.oldGenerationKept);

    e = expectedAfterRecovery(kFaultBeforeDb, true, -4);   // a damaged count cannot go negative
    CHECK(e.attemptsAfter == 1);
}

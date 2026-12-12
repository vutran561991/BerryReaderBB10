#include "doctest.h"

#include "core/jobdecision.h"
#include "core/jobqueue.h"

using namespace berryreader::core;

TEST_CASE("clampAttempts never returns a negative count")
{
    CHECK(clampAttempts(-5) == 0);
    CHECK(clampAttempts(0) == 0);
    CHECK(clampAttempts(2) == 2);
}

TEST_CASE("a completed run activates and resets the attempt count")
{
    const JobFinish finish = decideJobFinish(kRunCompleted, 2, true);
    CHECK(finish.action == kFinishActivate);
    CHECK(finish.attemptCount == 0);
    CHECK(finish.jobState == kBookReady);
    CHECK(finish.bookState == kBookReady);
}

TEST_CASE("a failed run goes back to the queue until the third attempt, then FAILED")
{
    JobFinish first = decideJobFinish(kRunBuildFailed, 0, true);
    CHECK(first.action == kFinishRetryLater);
    CHECK(first.attemptCount == 1);
    CHECK(first.jobState == kBookQueued);
    CHECK(first.bookState == kBookQueued);

    JobFinish second = decideJobFinish(kRunBuildFailed, 1, true);
    CHECK(second.action == kFinishRetryLater);
    CHECK(second.attemptCount == 2);

    JobFinish third = decideJobFinish(kRunBuildFailed, kMaxJobAttempts - 1, true);
    CHECK(third.action == kFinishFail);
    CHECK(third.attemptCount == kMaxJobAttempts);
    CHECK(third.jobState == kBookFailed);
    CHECK(third.bookState == kBookFailed);
}

TEST_CASE("a damaged negative count is clamped before it is raised")
{
    const JobFinish finish = decideJobFinish(kRunBuildFailed, -7, true);
    CHECK(finish.attemptCount == 1);
    CHECK(finish.action == kFinishRetryLater);
}

TEST_CASE("a count at the integer maximum does not wrap")
{
    const JobFinish finish = decideJobFinish(kRunBuildFailed, 0x7fffffff, true);
    CHECK(finish.attemptCount == 0x7fffffff);
    CHECK(finish.action == kFinishFail);
}

TEST_CASE("a stop or an unavailable file is not a failed attempt")
{
    const JobFinish stopped = decideJobFinish(kRunStopped, 1, true);
    CHECK(stopped.action == kFinishRequeueFree);
    CHECK(stopped.attemptCount == 1);
    CHECK(stopped.bookState == kBookQueued);
    const JobFinish gone = decideJobFinish(kRunFileUnavailable, 2, true);
    CHECK(gone.action == kFinishRequeueFree);
    CHECK(gone.attemptCount == 2);
    CHECK(gone.jobState == kBookQueued);
}

TEST_CASE("a stale token drops every result")
{
    const RunEnd ends[] = { kRunCompleted, kRunBuildFailed, kRunStopped, kRunFileUnavailable };
    for (int i = 0; i < 4; ++i) {
        CHECK(decideJobFinish(ends[i], 1, false).action == kFinishDrop);
    }
}

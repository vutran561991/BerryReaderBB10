#include "doctest.h"

#include <limits.h>

#include "core/searchrun.h"

using namespace berryreader::core;

TEST_CASE("a fresh state has no run")
{
    SearchRun s;
    CHECK(s.current() == 0);
    CHECK(!s.active());
    CHECK(!s.workerBusy());
    CHECK(!s.hasPending());
    CHECK(!s.acceptResult(0));
    int run = -1;
    CHECK(!s.takePending(&run));
    CHECK(!s.end(0));
}

TEST_CASE("a valid query followed by a rejected one drops the old results")
{
    SearchRun s;
    const int first = s.begin();
    int job = 0;
    REQUIRE(s.takePending(&job));
    CHECK(job == first);
    CHECK(s.acceptResult(first));

    CHECK(s.reject());  // tooShort / tooLong / invalid
    CHECK(!s.active());
    CHECK(!s.acceptResult(first));
    CHECK(!s.end(first));  // the old end is stale
    CHECK(!s.hasPending());
    // The worker is still busy with the old job until it reports back.
    CHECK(s.workerBusy());
    s.workerFinished(first);
    CHECK(!s.workerBusy());
    CHECK(!s.takePending(&job));
}

TEST_CASE("a second valid query makes the first stale and waits for the worker")
{
    SearchRun s;
    const int first = s.begin();
    int job = 0;
    REQUIRE(s.takePending(&job));
    const int second = s.begin();
    CHECK(second != first);
    CHECK(!s.acceptResult(first));
    CHECK(s.acceptResult(second));
    CHECK(s.hasPending());
    CHECK(!s.takePending(&job));  // the worker is still busy with the first
    s.workerFinished(first);
    CHECK(!s.end(first));         // stale end: no event for the page
    REQUIRE(s.takePending(&job));
    CHECK(job == second);
    s.workerFinished(second);
    CHECK(s.end(second));
    CHECK(!s.active());
}

TEST_CASE("clear then submit: the cleared run never answers")
{
    SearchRun s;
    const int first = s.begin();
    int job = 0;
    REQUIRE(s.takePending(&job));
    CHECK(s.reject());  // cancel or an emptied field
    const int second = s.begin();
    CHECK(!s.acceptResult(first));
    CHECK(s.acceptResult(second));
    s.workerFinished(first);
    REQUIRE(s.takePending(&job));
    CHECK(job == second);
}

TEST_CASE("no book: a rejection with nothing running reports no active run")
{
    SearchRun s;
    CHECK(!s.reject());
    CHECK(s.current() == 1);  // the intent still bumped the run
    CHECK(!s.active());
    const int run = s.begin();
    CHECK(run == 2);
    CHECK(!s.acceptResult(1));
}

TEST_CASE("the pending slot keeps only the newest request")
{
    SearchRun s;
    int job = 0;
    s.begin();
    REQUIRE(s.takePending(&job));
    const int a = s.begin();
    const int b = s.begin();
    const int c = s.begin();
    CHECK(a != b);
    CHECK(s.pendingRun() == c);
    s.workerFinished(job);
    REQUIRE(s.takePending(&job));
    CHECK(job == c);
    CHECK(!s.hasPending());
    CHECK(!s.takePending(&job));
}

TEST_CASE("a stale worker report does not free the worker")
{
    SearchRun s;
    int job = 0;
    const int first = s.begin();
    REQUIRE(s.takePending(&job));
    s.workerFinished(first + 7);
    CHECK(s.workerBusy());
    s.workerFinished(first);
    CHECK(!s.workerBusy());
}

TEST_CASE("an end for a finished run is accepted only once")
{
    SearchRun s;
    const int run = s.begin();
    CHECK(s.end(run));
    CHECK(!s.end(run));
    CHECK(!s.acceptResult(run));
}

TEST_CASE("run ids wrap past INT_MAX and skip 0")
{
    SearchRun s(INT_MAX - 1);
    const int a = s.begin();
    CHECK(a == INT_MAX);
    const int b = s.begin();
    CHECK(b == 1);
    CHECK(!s.acceptResult(a));
    CHECK(s.acceptResult(b));
    CHECK(s.reject());
    CHECK(s.current() == 2);
    // A negative start is treated as 0.
    SearchRun t(-5);
    CHECK(t.begin() == 1);
}

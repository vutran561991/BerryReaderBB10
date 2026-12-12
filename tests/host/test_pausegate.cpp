// Pause in place. The gate decides what a builder yield point does; a fake build
// loop shows that pause keeps the staging, resume continues the same work and cancel removes it.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/pausegate.h"

using namespace berryreader::core;

TEST_CASE("a new gate lets the worker continue")
{
    PauseGate gate;
    CHECK(gate.poll() == kYieldContinue);
    CHECK_FALSE(gate.isPaused());
    CHECK_FALSE(gate.isCancelled());
    CHECK(gate.pauseCount() == 0);
}

TEST_CASE("pause makes the worker wait and resume lets it go on")
{
    PauseGate gate;
    gate.requestPause();
    CHECK(gate.poll() == kYieldWait);
    CHECK(gate.isPaused());
    gate.resume();
    CHECK(gate.poll() == kYieldContinue);
    CHECK_FALSE(gate.isPaused());
}

TEST_CASE("a repeated pause request counts once; resume without pause changes nothing")
{
    PauseGate gate;
    gate.resume();
    CHECK(gate.poll() == kYieldContinue);
    gate.requestPause();
    gate.requestPause();
    CHECK(gate.pauseCount() == 1);
    gate.resume();
    gate.requestPause();
    CHECK(gate.pauseCount() == 2);
}

TEST_CASE("cancel wins over pause and is final")
{
    PauseGate gate;
    gate.requestPause();
    gate.cancel();
    CHECK(gate.poll() == kYieldCancel);
    CHECK_FALSE(gate.isPaused());   // a cancelled gate is not "paused": the worker must stop
    gate.resume();
    CHECK(gate.poll() == kYieldCancel);
    gate.requestPause();
    CHECK(gate.poll() == kYieldCancel);
    CHECK(gate.pauseCount() == 1);
}

TEST_CASE("cancel without a pause stops the worker")
{
    PauseGate gate;
    gate.cancel();
    CHECK(gate.poll() == kYieldCancel);
}

namespace {

/**
 * A build of N steps. Staging exists from the first step. `pauseAtStep` simulates another thread
 * asking for a pause once that many steps are done; cancel comes from the test.
 */
struct FakeBuild {
    FakeBuild()
        : pauseAtStep(-1), pauseAsked(false), stagingExists(false), stepsDone(0),
          committed(false), stagingRemoved(false) {}

    /** Runs steps until done, cancelled or blocked; returns true when it is blocked (paused). */
    bool run(int total, PauseGate *gate)
    {
        stagingExists = true;
        while (stepsDone < total) {
            if (stepsDone == pauseAtStep && !pauseAsked) {
                pauseAsked = true;
                gate->requestPause();
            }
            const YieldAction action = gate->poll();   // the yield point before each step
            if (action == kYieldWait) {
                return true;                           // blocked here; staging stays
            }
            if (action == kYieldCancel) {
                stagingExists = false;                 // cancel cleans staging up
                stagingRemoved = true;
                return false;
            }
            ++stepsDone;
            trace.push_back(stepsDone);
        }
        committed = true;
        return false;
    }

    int pauseAtStep;
    bool pauseAsked;
    bool stagingExists;
    int stepsDone;
    bool committed;
    bool stagingRemoved;
    std::vector<int> trace;
};

} // namespace

TEST_CASE("a paused build keeps its staging and continues with the same work")
{
    PauseGate freeGate;
    FakeBuild plain;
    CHECK_FALSE(plain.run(6, &freeGate));

    PauseGate gate;
    FakeBuild build;
    build.pauseAtStep = 3;
    CHECK(build.run(6, &gate));          // waits at the yield point before step 4
    CHECK(build.stagingExists);          // pause never deletes staging
    CHECK(build.stepsDone == 3);
    CHECK_FALSE(build.committed);
    CHECK(build.run(6, &gate));          // still waiting: no progress while paused
    CHECK(build.stepsDone == 3);

    gate.resume();
    CHECK_FALSE(build.run(6, &gate));
    CHECK(build.committed);
    CHECK(build.stepsDone == 6);
    CHECK(build.trace == plain.trace);   // identical work as an uninterrupted build
}

TEST_CASE("a cancel while paused removes the staging")
{
    PauseGate gate;
    FakeBuild build;
    build.pauseAtStep = 2;
    CHECK(build.run(5, &gate));
    CHECK(build.stagingExists);
    gate.cancel();
    CHECK_FALSE(build.run(5, &gate));
    CHECK_FALSE(build.stagingExists);
    CHECK(build.stagingRemoved);
    CHECK_FALSE(build.committed);
}

TEST_CASE("the gap tracker keeps the longest gap and ignores the time spent waiting")
{
    YieldGapTracker tracker;
    CHECK(tracker.longestGapUs() == 0);
    tracker.onYield(1000);            // starts the measurement
    tracker.onYield(1500);            // gap 500
    tracker.onYield(4500);            // gap 3000
    tracker.onYield(5000);            // gap 500
    CHECK(tracker.longestGapUs() == 3000);
    CHECK(tracker.yieldCount() == 4);

    tracker.onWaitBegin(6000);        // gap 1000 closes, then the worker waits
    tracker.onWaitEnd(1006000);       // one second paused: not counted
    tracker.onYield(1006200);         // gap 200
    CHECK(tracker.longestGapUs() == 3000);
    CHECK(tracker.yieldCount() == 6);
}

TEST_CASE("the gap tracker handles a clock that goes backwards and reset")
{
    YieldGapTracker tracker;
    tracker.onYield(5000);
    tracker.onYield(4000);            // backwards: no negative gap, no change
    CHECK(tracker.longestGapUs() == 0);
    tracker.onYield(9000);
    CHECK(tracker.longestGapUs() == 5000);
    tracker.reset();
    CHECK(tracker.longestGapUs() == 0);
    CHECK(tracker.yieldCount() == 0);
    tracker.onYield(10);              // after reset the first yield only starts the measurement
    CHECK(tracker.longestGapUs() == 0);
}

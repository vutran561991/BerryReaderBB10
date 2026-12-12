#include "doctest.h"

#include "core/inputcoalescer.h"

using namespace berryreader::core;

TEST_CASE("consecutive scroll deltas merge into one command")
{
    InputCoalescer c;
    CHECK(c.empty());
    CHECK(c.pushScroll(0));  // nothing to do, accepted
    CHECK(c.empty());
    CHECK(c.pushScroll(10));
    CHECK(c.pushScroll(15));
    CHECK(c.pushScroll(-5));
    CHECK(c.size() == 1);
    CHECK(c.mergedScrolls() == 2);
    InputCommand cmd;
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.kind == kInputScroll);
    CHECK(cmd.value == 20);
    CHECK_FALSE(c.pop(&cmd));
    CHECK(c.pop(0) == false);
}

TEST_CASE("a scroll that cancels out leaves no command")
{
    InputCoalescer c;
    c.pushScroll(30);
    c.pushScroll(-30);
    CHECK(c.empty());
}

TEST_CASE("merged scroll is clamped to its pixel bound")
{
    InputCoalescer c;
    c.pushScroll(kMaxMergedScrollPx - 5);
    c.pushScroll(100);
    InputCommand cmd;
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.value == kMaxMergedScrollPx);
    c.pushScroll(-(kMaxMergedScrollPx - 5));
    c.pushScroll(-100);
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.value == -kMaxMergedScrollPx);
    // A single huge first delta is clamped too.
    c.pushScroll(kMaxMergedScrollPx * 3);
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.value == kMaxMergedScrollPx);
    c.pushScroll(-kMaxMergedScrollPx * 3);
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.value == -kMaxMergedScrollPx);
}

TEST_CASE("discrete steps are never merged, dropped or reordered")
{
    InputCoalescer c;
    CHECK(c.pushStep(1));
    CHECK(c.pushStep(1));
    CHECK(c.pushStep(-1));
    CHECK(c.pushStep(0));  // zero goes forwards
    CHECK(c.size() == 4);
    CHECK(c.acceptedSteps() == 4);
    const int expected[4] = {1, 1, -1, 1};
    for (int i = 0; i < 4; ++i) {
        InputCommand cmd;
        REQUIRE(c.pop(&cmd));
        CHECK(cmd.kind == kInputStep);
        CHECK(cmd.value == expected[i]);
    }
    CHECK(c.empty());
}

TEST_CASE("a scroll is not merged across a step, order is kept")
{
    InputCoalescer c;
    c.pushScroll(10);
    c.pushStep(1);
    c.pushScroll(20);
    c.pushScroll(5);
    CHECK(c.size() == 3);
    InputCommand cmd;
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.kind == kInputScroll);
    CHECK(cmd.value == 10);
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.kind == kInputStep);
    REQUIRE(c.pop(&cmd));
    CHECK(cmd.kind == kInputScroll);
    CHECK(cmd.value == 25);
}

TEST_CASE("the queue is bounded: steps are refused and counted, merged scrolls still fit")
{
    InputCoalescer c;
    for (std::size_t i = 0; i < kMaxQueuedInputCommands; ++i) {
        CHECK(c.pushStep(1));
    }
    CHECK(c.size() == kMaxQueuedInputCommands);
    CHECK_FALSE(c.pushStep(1));
    CHECK(c.rejectedSteps() == 1);
    CHECK(c.acceptedSteps() == kMaxQueuedInputCommands);
    // A scroll cannot start a new command now, and the newest command is a step: dropped.
    CHECK_FALSE(c.pushScroll(5));
    CHECK(c.droppedScrolls() == 1);
    CHECK(c.size() == kMaxQueuedInputCommands);
    c.clear();
    CHECK(c.empty());

    // With a scroll at the tail a full queue still takes more scroll (merge needs no room).
    for (std::size_t i = 0; i + 1 < kMaxQueuedInputCommands; ++i) {
        c.pushStep(-1);
    }
    CHECK(c.pushScroll(7));
    CHECK(c.size() == kMaxQueuedInputCommands);
    CHECK(c.pushScroll(8));
    CHECK(c.size() == kMaxQueuedInputCommands);
}

TEST_CASE("scroll animation delivers exactly its distance, eased")
{
    ScrollAnimation a;
    CHECK_FALSE(a.active());
    CHECK(a.advance(100) == 0);
    CHECK(a.remainingPx() == 0);
    CHECK(a.start(300, 1000, 100) == 0);
    CHECK(a.active());
    CHECK(a.remainingPx() == 300);
    int sum = 0;
    int first = a.advance(1020);   // 20% of the time: well past 20% of the distance (ease-out)
    CHECK(first > 60);
    sum += first;
    sum += a.advance(1050);
    sum += a.advance(1050);        // same instant again: nothing new
    sum += a.advance(1500);        // past the end
    CHECK(sum == 300);
    CHECK_FALSE(a.active());
    CHECK(a.advance(2000) == 0);
}

TEST_CASE("scroll animation works backwards and ignores a clock that goes back")
{
    ScrollAnimation a;
    a.start(-200, 500, 100);
    CHECK(a.advance(400) == 0);  // before the start: nothing yet
    int sum = a.advance(600);
    CHECK(sum == -200);
    CHECK_FALSE(a.active());
}

TEST_CASE("a new animation supersedes the running one without losing distance")
{
    ScrollAnimation a;
    a.start(100, 0, 100);
    int sum = a.advance(50);
    CHECK(sum > 0);
    CHECK(sum < 100);
    CHECK(a.start(100, 50, 100) == 1);  // one running animation cancelled
    CHECK(a.supersededCount() == 1);
    CHECK(a.remainingPx() == 200 - sum);
    sum += a.advance(400);
    CHECK(sum == 200);
    CHECK_FALSE(a.active());
}

TEST_CASE("opposite distances can cancel out and durations are clamped")
{
    ScrollAnimation a;
    a.start(80, 0, 100);
    CHECK(a.start(-80, 0, 100) == 1);
    CHECK_FALSE(a.active());  // nothing left to scroll

    a.start(50, 0, 1);        // clamped up to 16 ms
    CHECK(a.advance(16) == 50);
    a.start(50, 0, 100000);   // clamped down to 1000 ms
    CHECK(a.advance(500) < 50);
    CHECK(a.active());
    CHECK(a.advance(1000) > 0);
    CHECK_FALSE(a.active());
}

TEST_CASE("finish returns what is left, cancel drops it")
{
    ScrollAnimation a;
    a.start(100, 0, 100);
    const int got = a.advance(20);
    CHECK(a.finish() == 100 - got);
    CHECK_FALSE(a.active());
    CHECK(a.finish() == 0);
    a.start(100, 0, 100);
    a.cancel();
    CHECK_FALSE(a.active());
    CHECK(a.remainingPx() == 0);
}

TEST_CASE("a refused command can be put back and keeps its place")
{
    InputCoalescer c;
    c.pushStep(1);
    c.pushScroll(30);
    InputCommand first;
    REQUIRE(c.pop(&first));
    CHECK(first.kind == kInputStep);
    c.pushFront(first);
    CHECK(c.size() == 2);
    InputCommand again, second;
    REQUIRE(c.pop(&again));
    CHECK(again.kind == kInputStep);
    CHECK(again.value == 1);
    REQUIRE(c.pop(&second));
    CHECK(second.kind != kInputStep);
    CHECK(second.value == 30);
}

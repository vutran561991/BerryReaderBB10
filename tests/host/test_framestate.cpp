// Regression tests for the frame-visibility and input-latency fixes (review of b95c352, item 3).
#include "doctest.h"

#include "core/framestate.h"
#include "core/inputcoalescer.h"

using namespace berryreader::core;

TEST_CASE("a frame is committed only once the page is visible")
{
    FrameVisibility v;
    v.frameArrived(true);
    CHECK_FALSE(v.commitDue());       // not handed to the surface yet

    v.presented(kPresentShown);
    CHECK(v.shown());
    CHECK(v.commitDue());
    v.committed();
    CHECK_FALSE(v.commitPending());
}

TEST_CASE("a paused surface accepts a frame but the page is not seen until it resumes")
{
    FrameVisibility v;
    v.frameArrived(true);
    v.presented(kPresentWaiting);     // CPU/GPU presentFrame() while paused
    CHECK(v.waiting());
    CHECK_FALSE(v.shown());
    CHECK_FALSE(v.commitDue());       // no ready/moved, no position saved for an unseen page
    CHECK(v.commitPending());
    CHECK_FALSE(v.needsPresent());    // the surface itself shows it on resume

    v.shownLater();                   // resume
    CHECK(v.shown());
    CHECK(v.commitDue());
    v.committed();

    // shownLater() with nothing waiting changes nothing.
    FrameVisibility idle;
    idle.shownLater();
    CHECK_FALSE(idle.shown());
}

TEST_CASE("a failed present leaves the page unseen and asks for the right frame again")
{
    FrameVisibility v;
    v.frameArrived(true);
    v.presented(kPresentFailed);
    CHECK_FALSE(v.shown());
    CHECK(v.needsPresent());
    CHECK_FALSE(v.commitDue());

    // Attach/resume retries the held pixels and succeeds: now the frame counts.
    v.presented(kPresentShown);
    CHECK_FALSE(v.needsPresent());
    CHECK(v.commitDue());
}

TEST_CASE("an unchanged frame is committed at once only when the page it repeats is on screen")
{
    FrameVisibility v;
    v.frameArrived(true);
    v.presented(kPresentShown);
    v.committed();

    // The engine says "unchanged" (a chapter-edge move): same page, still shown, commit now.
    CHECK_FALSE(v.frameArrived(false));
    CHECK(v.commitDue());
    v.committed();

    // The first page was never shown (failed) and the engine then reports "unchanged":
    // it must not count as seen, and the held pixels must be presented again.
    FrameVisibility lost;
    lost.frameArrived(true);
    lost.presented(kPresentFailed);
    lost.frameArrived(false);
    CHECK_FALSE(lost.shown());
    CHECK(lost.needsPresent());
    CHECK_FALSE(lost.commitDue());
}

TEST_CASE("a newer frame supersedes one that was never seen")
{
    FrameVisibility v;
    v.frameArrived(true);
    v.presented(kPresentWaiting);
    CHECK(v.frameArrived(true));      // page 2 arrives while page 1 still waits
    CHECK(v.supersededCount() == 1);
    CHECK_FALSE(v.shown());
    v.presented(kPresentWaiting);
    v.shownLater();
    CHECK(v.commitDue());             // one commit, for the newest page only
}

TEST_CASE("a lost display and a book switch reset what was shown")
{
    FrameVisibility v;
    v.frameArrived(true);
    v.presented(kPresentShown);
    v.committed();
    v.displayLost();
    CHECK_FALSE(v.shown());
    CHECK(v.needsPresent());          // the held frame is shown again after attach

    v.reset();
    CHECK_FALSE(v.needsPresent());
    CHECK_FALSE(v.commitPending());
    // The old book's page cannot be "unchanged" in the new session.
    v.frameArrived(false);
    CHECK_FALSE(v.shown());
}

TEST_CASE("input latency counts from receipt, including the wait in the queue")
{
    InputCoalescer queue;
    queue.pushScroll(10, 1000);       // received at t=1000
    queue.pushScroll(15, 1040);       // merged: the command keeps the oldest receipt
    InputCommand cmd;
    REQUIRE(queue.pop(&cmd));
    CHECK(cmd.value == 25);
    CHECK(cmd.receivedMs == 1000);

    InputLatencyTracker t;
    t.sent(7, cmd.receivedMs);        // sent to the worker at t=1180 (waited 180 ms in the queue)
    CHECK(t.visible(7, 1230) == 230); // 230 ms from receipt, not 50 ms from sending
}

TEST_CASE("a latency sample is tied to the exact input and completes once")
{
    InputLatencyTracker t;
    t.sent(1, 100);
    t.sent(2, 120);
    CHECK(t.visible(0, 150) == -1);   // a frame with no tag (a style change, a relayout)
    CHECK(t.visible(9, 150) == -1);   // another command's frame
    CHECK(t.visible(2, 160) == 40);
    CHECK(t.visible(2, 170) == -1);   // already completed: a repeated frame adds nothing
    t.abandon(1);                     // its frame was superseded before it was seen
    CHECK(t.visible(1, 200) == -1);
    CHECK(t.tracked() == 0);

    t.sent(3, -1);                    // an animation tick: no sample wanted
    CHECK(t.visible(3, 300) == -1);
}

TEST_CASE("the tracker stays bounded")
{
    InputLatencyTracker t;
    for (int i = 1; i <= static_cast<int>(kMaxTrackedInputs) + 5; ++i) {
        t.sent(i, i);
    }
    CHECK(t.tracked() == kMaxTrackedInputs);
    CHECK(t.evictedCount() == 5);
    CHECK(t.visible(1, 50) == -1);    // evicted
    CHECK(t.visible(static_cast<int>(kMaxTrackedInputs) + 5, 100) ==
          100 - (static_cast<int>(kMaxTrackedInputs) + 5));
}

TEST_CASE("consecutive page turns each get their own sample")
{
    FrameVisibility v;
    InputLatencyTracker t;
    long long samples[3] = { -1, -1, -1 };
    const long long received[3] = { 1000, 1050, 1100 };
    for (int i = 0; i < 3; ++i) {
        t.sent(i + 1, received[i]);
    }
    for (int i = 0; i < 3; ++i) {
        v.frameArrived(true);
        v.presented(kPresentShown);
        REQUIRE(v.commitDue());
        samples[i] = t.visible(i + 1, received[i] + 90 + i);
        v.committed();
    }
    CHECK(samples[0] == 90);
    CHECK(samples[1] == 91);
    CHECK(samples[2] == 92);
}

// Memory audit: the viewport kept a full copy of every frame next to the surface buffer.
TEST_CASE("the copy of a frame is dropped once a surface holds it")
{
    int cpu = 0;
    int gpu = 0;
    FrameHolder holder;
    CHECK_FALSE(holder.heldBy(&cpu));
    CHECK_FALSE(holder.heldBy(0));

    CHECK(holder.presented(&cpu, kPresentShown));
    CHECK(holder.heldBy(&cpu));
    CHECK_FALSE(holder.heldBy(&gpu));       // another backend needs the page again
    CHECK(holder.presented(&gpu, kPresentWaiting));
    CHECK(holder.heldBy(&gpu));
    CHECK_FALSE(holder.heldBy(&cpu));

    holder.released(&cpu);                  // not the holder: no change
    CHECK(holder.heldBy(&gpu));
    holder.released(&gpu);
    CHECK_FALSE(holder.heldBy(&gpu));
}

TEST_CASE("a failed present keeps the copy, and new pixels outdate the surface")
{
    int cpu = 0;
    FrameHolder holder;
    CHECK_FALSE(holder.presented(&cpu, kPresentFailed));
    CHECK_FALSE(holder.heldBy(&cpu));
    CHECK(holder.presented(&cpu, kPresentShown));
    CHECK_FALSE(holder.presented(&cpu, kPresentFailed));  // a re-present that failed
    CHECK_FALSE(holder.heldBy(&cpu));
    CHECK(holder.presented(&cpu, kPresentShown));
    holder.clear();
    CHECK_FALSE(holder.heldBy(&cpu));
}

TEST_CASE("background and low memory free only a frame the display already shows")
{
    FrameVisibility v;
    CHECK_FALSE(canReleaseFrame(v));
    v.frameArrived(true);
    CHECK_FALSE(canReleaseFrame(v));        // not presented
    v.presented(kPresentWaiting);
    CHECK_FALSE(canReleaseFrame(v));        // pending frame: its pixels are all there is
    v.shownLater();
    CHECK(canReleaseFrame(v));
    v.displayLost();
    CHECK_FALSE(canReleaseFrame(v));
    v.presented(kPresentFailed);
    CHECK_FALSE(canReleaseFrame(v));
}

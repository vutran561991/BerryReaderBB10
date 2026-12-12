#include "doctest.h"

#include <string>
#include <vector>

#include "core/renderscheduler.h"

using namespace berryreader::core;

TEST_CASE("priorities order input above layout above preloads, names are stable")
{
    CHECK(kPrioInputVisible > kPrioLayoutVisible);
    CHECK(kPrioLayoutVisible > kPrioPreloadNext);
    CHECK(kPrioPreloadNext > kPrioPreloadPrev);
    CHECK(kPrioPreloadPrev > kPrioPreloadNextChapter);
    CHECK(kPrioPreloadNextChapter > kPrioIdle);
    CHECK_FALSE(isSpeculativePriority(kPrioInputVisible));
    CHECK_FALSE(isSpeculativePriority(kPrioLayoutVisible));
    CHECK(isSpeculativePriority(kPrioPreloadNext));
    CHECK(isSpeculativePriority(kPrioIdle));
    CHECK(std::string(priorityName(kPrioInputVisible)) == "input-visible");
    CHECK(std::string(priorityName(kPrioLayoutVisible)) == "layout-visible");
    CHECK(std::string(priorityName(kPrioPreloadNext)) == "preload-next");
    CHECK(std::string(priorityName(kPrioPreloadPrev)) == "preload-prev");
    CHECK(std::string(priorityName(kPrioPreloadNextChapter)) == "preload-next-chapter");
    CHECK(std::string(priorityName(kPrioIdle)) == "idle");
    CHECK(std::string(priorityName(99)) == "unknown");
    CHECK(std::string(preloadKindName(kPreloadPageNext)) == "page-next");
    CHECK(std::string(preloadKindName(kPreloadPagePrev)) == "page-prev");
    CHECK(std::string(preloadKindName(kPreloadWindowNext)) == "window-next");
    CHECK(std::string(preloadKindName(kPreloadWindowPrev)) == "window-prev");
    CHECK(std::string(preloadKindName(kPreloadChapterNext)) == "chapter-next");
    CHECK(std::string(preloadKindName(-1)) == "unknown");
}

TEST_CASE("profiles: eco preloads less and never animates, unknown text means balanced")
{
    CHECK(profileFromText("eco") == kProfileEco);
    CHECK(profileFromText("balanced") == kProfileBalanced);
    CHECK(profileFromText("") == kProfileBalanced);
    CHECK(profileFromText("turbo") == kProfileBalanced);
    CHECK(std::string(profileName(kProfileEco)) == "eco");
    CHECK(std::string(profileName(kProfileBalanced)) == "balanced");

    const ProfileLimits bal = profileLimits(kProfileBalanced);
    const ProfileLimits eco = profileLimits(kProfileEco);
    CHECK(bal.slideAnimation);
    CHECK_FALSE(eco.slideAnimation);
    CHECK(eco.preloadAheadPages <= bal.preloadAheadPages);
    CHECK(eco.preloadBehindPages < bal.preloadBehindPages);
    CHECK(eco.preloadNextChapter == false);
    CHECK(bal.preloadNextChapter);
    CHECK(eco.maxQueuedTasks < bal.maxQueuedTasks);
    CHECK(eco.maxSpeculativeTasks < bal.maxSpeculativeTasks);
}

TEST_CASE("planPreload follows the reading direction and the profile")
{
    const ProfileLimits bal = profileLimits(kProfileBalanced);
    PreloadSituation mid;
    mid.paged = true;
    mid.lastDir = 1;
    mid.pagesAfter = 10;
    mid.pagesBefore = 10;
    mid.windowHasNext = true;
    mid.windowHasPrev = true;
    mid.hasNextChapter = true;

    // Middle of a window: the two neighbouring frames only, the forward one first.
    PreloadPlan plan = planPreload(bal, mid);
    REQUIRE(plan.count == 2);
    CHECK(plan.items[0].kind == kPreloadPageNext);
    CHECK(plan.items[0].priority == kPrioPreloadNext);
    CHECK(plan.items[1].kind == kPreloadPagePrev);
    CHECK(plan.items[1].priority == kPrioPreloadPrev);

    // Reading backwards swaps which side is urgent.
    PreloadSituation back = mid;
    back.lastDir = -1;
    plan = planPreload(bal, back);
    REQUIRE(plan.count == 2);
    CHECK(plan.items[0].kind == kPreloadPagePrev);
    CHECK(plan.items[0].priority == kPrioPreloadNext);
    CHECK(plan.items[1].kind == kPreloadPageNext);

    // Near the end of the window the next window is added.
    PreloadSituation nearEnd = mid;
    nearEnd.pagesAfter = 1;
    plan = planPreload(bal, nearEnd);
    REQUIRE(plan.count == 3);
    bool sawWindow = false;
    for (int i = 0; i < plan.count; ++i) {
        sawWindow = sawWindow || plan.items[i].kind == kPreloadWindowNext;
    }
    CHECK(sawWindow);
    for (int i = 1; i < plan.count; ++i) {
        CHECK(plan.items[i - 1].priority >= plan.items[i].priority);
    }

    // No next window left: the next chapter, at the lowest preload priority.
    PreloadSituation chapterEnd = mid;
    chapterEnd.pagesAfter = 0;
    chapterEnd.windowHasNext = false;
    plan = planPreload(bal, chapterEnd);
    REQUIRE(plan.count == 2);  // page-prev and chapter-next (no page after)
    CHECK(plan.items[plan.count - 1].kind == kPreloadChapterNext);
    CHECK(plan.items[plan.count - 1].priority == kPrioPreloadNextChapter);

    // The previous window only when reading backwards near its start.
    PreloadSituation startBack = back;
    startBack.pagesBefore = 1;
    plan = planPreload(bal, startBack);
    bool sawPrevWindow = false;
    for (int i = 0; i < plan.count; ++i) {
        sawPrevWindow = sawPrevWindow || plan.items[i].kind == kPreloadWindowPrev;
    }
    CHECK(sawPrevWindow);
    PreloadSituation startFwd = mid;
    startFwd.pagesBefore = 1;
    plan = planPreload(bal, startFwd);
    for (int i = 0; i < plan.count; ++i) {
        CHECK(plan.items[i].kind != kPreloadWindowPrev);
    }

    // Scroll mode never preloads frames.
    PreloadSituation scroll = mid;
    scroll.paged = false;
    plan = planPreload(bal, scroll);
    CHECK(plan.count == 0);

    // Eco: no previous frame, no previous window, no next chapter.
    const ProfileLimits eco = profileLimits(kProfileEco);
    plan = planPreload(eco, mid);
    REQUIRE(plan.count == 1);
    CHECK(plan.items[0].kind == kPreloadPageNext);
    plan = planPreload(eco, chapterEnd);
    CHECK(plan.count == 0);
    PreloadSituation ecoBack = startBack;
    plan = planPreload(eco, ecoBack);
    for (int i = 0; i < plan.count; ++i) {
        CHECK(plan.items[i].kind != kPreloadWindowPrev);
    }

    // Nothing after / before the page means no frame for that side.
    PreloadSituation single = mid;
    single.pagesAfter = 0;
    single.pagesBefore = 0;
    single.windowHasNext = false;
    single.hasNextChapter = false;
    plan = planPreload(bal, single);
    CHECK(plan.count == 0);
}

TEST_CASE("scheduler pops by priority, then arrival order")
{
    RenderScheduler s;
    const int session = 5;
    const unsigned long a = s.push(kPrioPreloadNext, session, 0, 0, 0);
    const unsigned long b = s.push(kPrioLayoutVisible, session, 0, 0, 0);
    const unsigned long c = s.push(kPrioInputVisible, session, 0, 0, 0);
    const unsigned long d = s.push(kPrioLayoutVisible, session, 0, 0, 0);
    CHECK(a != 0);
    CHECK(s.size() == 4);
    CHECK(s.visibleCount() == 3);
    CHECK(s.speculativeCount() == 1);
    CHECK(s.countAt(kPrioLayoutVisible) == 2);

    SchedulerTask t;
    REQUIRE(s.pop(session, &t, 0));
    CHECK(t.id == c);
    REQUIRE(s.pop(session, &t, 0));
    CHECK(t.id == b);  // older of the two layout tasks
    REQUIRE(s.pop(session, &t, 0));
    CHECK(t.id == d);
    REQUIRE(s.pop(session, &t, 0));
    CHECK(t.id == a);  // speculative work only after every visible task
    CHECK_FALSE(s.pop(session, &t, 0));
    CHECK(s.stats().pushed == 4);
    CHECK(s.stats().popped == 4);
    CHECK(s.stats().maxDepth == 4);
    // pop with a null output still removes
    s.push(kPrioIdle, session, 0, 0, 0);
    CHECK(s.pop(session, 0, 0));
    CHECK(s.size() == 0);
}

TEST_CASE("visible work cancels speculative work and preempts it")
{
    RenderScheduler s;
    const int session = 1;
    s.push(kPrioPreloadNext, session, 11, 0, 0);
    s.push(kPrioPreloadPrev, session, 12, 0, 0);
    s.push(kPrioPreloadNextChapter, session, 13, 0, 0);
    const unsigned long visible = s.push(kPrioInputVisible, session, 0, 0, 0);
    std::vector<unsigned long> dropped;
    CHECK(s.cancelSpeculative(&dropped) == 3);
    CHECK(dropped.size() == 3);
    CHECK(s.size() == 1);
    CHECK(s.stats().droppedSpeculative == 3);
    SchedulerTask t;
    REQUIRE(s.pop(session, &t, 0));
    CHECK(t.id == visible);
    CHECK(s.cancelSpeculative(0) == 0);
}

TEST_CASE("stale tasks are dropped unless flagged to keep, close and style survive a switch")
{
    RenderScheduler s;
    const unsigned long move = s.push(kPrioInputVisible, 1, 0, 0, 0);
    const unsigned long style = s.push(kPrioLayoutVisible, 1, 0, kTaskKeepWhenStale, 0);
    const unsigned long fresh = s.push(kPrioLayoutVisible, 2, 0, 0, 0);
    (void)move;
    std::vector<unsigned long> dropped;
    SchedulerTask t;
    REQUIRE(s.pop(2, &t, &dropped));
    REQUIRE(dropped.size() == 1);  // the move of session 1
    CHECK(dropped[0] == move);
    CHECK(t.id == style);          // older of the two layout tasks, kept
    REQUIRE(s.pop(2, &t, &dropped));
    CHECK(t.id == fresh);
    CHECK(s.stats().droppedStale == 1);

    s.push(kPrioInputVisible, 1, 0, 0, 0);
    s.push(kPrioInputVisible, 1, 0, kTaskKeepWhenStale, 0);
    CHECK(s.cancelStale(2, 0) == 1);
    CHECK(s.size() == 1);
}

TEST_CASE("a barrier holds back every task queued after it")
{
    RenderScheduler s;
    const unsigned long open = s.push(kPrioLayoutVisible, 3, 0, kTaskBarrier, 0);
    const unsigned long move = s.push(kPrioInputVisible, 3, 0, 0, 0);
    const unsigned long lateBarrier = s.push(kPrioLayoutVisible, 3, 0, kTaskBarrier, 0);
    SchedulerTask t;
    REQUIRE(s.pop(3, &t, 0));
    CHECK(t.id == open);  // the higher-priority move may not overtake the open
    REQUIRE(s.pop(3, &t, 0));
    CHECK(t.id == move);
    REQUIRE(s.pop(3, &t, 0));
    CHECK(t.id == lateBarrier);
}

TEST_CASE("a newer task of the same group replaces the queued one")
{
    RenderScheduler s;
    std::vector<unsigned long> dropped;
    const unsigned long first = s.push(kPrioLayoutVisible, 1, 7, kTaskKeepWhenStale, &dropped);
    CHECK(dropped.empty());
    const unsigned long second = s.push(kPrioLayoutVisible, 1, 7, kTaskKeepWhenStale, &dropped);
    REQUIRE(dropped.size() == 1);
    CHECK(dropped[0] == first);
    CHECK(s.size() == 1);
    CHECK(s.stats().replaced == 1);
    SchedulerTask t;
    REQUIRE(s.pop(1, &t, 0));
    CHECK(t.id == second);
}

TEST_CASE("speculative cap: a more urgent preload evicts a less urgent one, an equal one is refused")
{
    RenderScheduler s;
    s.setProfile(kProfileEco);  // two speculative tasks at most
    CHECK(s.profile() == kProfileEco);
    CHECK(s.limits().maxSpeculativeTasks == 2);
    std::vector<unsigned long> dropped;
    const unsigned long chapter = s.push(kPrioPreloadNextChapter, 1, 0, 0, &dropped);
    const unsigned long prev = s.push(kPrioPreloadPrev, 1, 0, 0, &dropped);
    CHECK(chapter != 0);
    CHECK(prev != 0);
    // Same priority as the weakest: refused.
    CHECK(s.push(kPrioPreloadNextChapter, 1, 0, 0, &dropped) == 0);
    CHECK(s.stats().rejected == 1);
    // More urgent: evicts the next-chapter task.
    const unsigned long next = s.push(kPrioPreloadNext, 1, 0, 0, &dropped);
    CHECK(next != 0);
    REQUIRE(dropped.size() == 1);
    CHECK(dropped[0] == chapter);
    CHECK(s.stats().evicted == 1);
    CHECK(s.speculativeCount() == 2);
    // Equal priorities: the oldest is the victim, but only when the newcomer is more urgent.
    CHECK(s.push(kPrioPreloadPrev, 1, 0, 0, 0) == 0);
}

TEST_CASE("queue cap: speculative work makes room for visible work, never the other way round")
{
    RenderScheduler s;
    s.setProfile(kProfileEco);  // 16 tasks, 2 speculative
    std::vector<unsigned long> dropped;
    for (int i = 0; i < 15; ++i) {
        CHECK(s.push(kPrioLayoutVisible, 1, 0, 0, &dropped) != 0);
    }
    CHECK(s.push(kPrioPreloadNext, 1, 0, 0, &dropped) != 0);
    CHECK(s.size() == 16);
    // Full queue: speculative work cannot push anything out.
    CHECK(s.push(kPrioPreloadPrev, 1, 0, 0, &dropped) == 0);
    CHECK(s.size() == 16);
    // A visible task evicts the speculative one.
    CHECK(s.push(kPrioInputVisible, 1, 0, 0, &dropped) != 0);
    CHECK(s.size() == 16);
    CHECK(s.speculativeCount() == 0);
    CHECK(s.stats().evicted == 1);
    // Visible work only: another visible task is refused instead of evicting visible work.
    CHECK(s.push(kPrioInputVisible, 1, 0, 0, &dropped) == 0);
    CHECK(s.size() == 16);
    CHECK(s.clear(&dropped) == 16);
    CHECK(s.size() == 0);
}

TEST_CASE("priorities outside the range are clamped")
{
    RenderScheduler s;
    const unsigned long low = s.push(-5, 1, 0, 0, 0);
    const unsigned long high = s.push(50, 1, 0, 0, 0);
    SchedulerTask t;
    REQUIRE(s.pop(1, &t, 0));
    CHECK(t.id == high);
    CHECK(t.priority == kPrioInputVisible);
    REQUIRE(s.pop(1, &t, 0));
    CHECK(t.id == low);
    CHECK(t.priority == kPrioIdle);
}

TEST_CASE("slide animation needs the user toggle, scroll mode and a profile that animates")
{
    CHECK_FALSE(slideAnimationAllowed(kProfileBalanced, false, false));  // default: off
    CHECK(slideAnimationAllowed(kProfileBalanced, true, false));
    CHECK_FALSE(slideAnimationAllowed(kProfileBalanced, true, true));    // paged mode
    CHECK_FALSE(slideAnimationAllowed(kProfileEco, true, false));        // Eco never animates
    CHECK_FALSE(slideAnimationAllowed(kProfileEco, false, false));
}

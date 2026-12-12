// The resource governor with a fake clock.
#include "doctest.h"

#include "core/resourcegovernor.h"

using namespace berryreader::core;

namespace {

/** A clock the test moves by hand: wall and thread CPU time in microseconds. */
class FakeClock : public IClock
{
public:
    FakeClock() : wall(1000000), cpu(0) {}
    unsigned long long wallMicros() { return wall; }
    unsigned long long threadCpuMicros() { return cpu; }
    /** Busy work: both clocks advance. */
    void burn(unsigned long long micros) { wall += micros; cpu += micros; }
    /** Waiting: only the wall clock advances. */
    void idle(unsigned long long micros) { wall += micros; }

    unsigned long long wall;
    unsigned long long cpu;
};

GovernorInputs inputs(GovernorProfile profile, GovernorContext context)
{
    GovernorInputs in;
    in.profile = profile;
    in.context = context;
    return in;
}

/** Runs one slice of `cpuMicros` of work and returns the sleep the governor asks for. */
unsigned long runSlice(ResourceGovernor *gov, FakeClock *clock, unsigned long long cpuMicros)
{
    gov->beginSlice();
    clock->burn(cpuMicros);
    gov->endSlice();
    return gov->sleepBeforeNextSliceMs();
}

} // namespace

TEST_CASE("the cap tables: Balanced and Eco for each context")
{
    CHECK(contextCapPercent(kProfileBalanced, kContextLibraryIdle) == 25);
    CHECK(contextCapPercent(kProfileEco, kContextLibraryIdle) == 8);
    CHECK(contextCapPercent(kProfileBalanced, kContextStaticReading) == 12);
    CHECK(contextCapPercent(kProfileEco, kContextStaticReading) == 5);
    CHECK(contextCapPercent(kProfileBalanced, kContextSettings) == 8);
    CHECK(contextCapPercent(kProfileEco, kContextSettings) == 5);
    CHECK(batteryCapPercent(kProfileBalanced) == 8);
    CHECK(batteryCapPercent(kProfileEco) == 3);
    CHECK(contextCapPercent(kProfileBalanced, static_cast<GovernorContext>(99)) == 8);
    CHECK(contextCapPercent(kProfileEco, static_cast<GovernorContext>(99)) == 5);
}

TEST_CASE("the effective cap is the context cap with no other input")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    CHECK(gov.effectiveCapPercent() == 25);
    gov.update(inputs(kProfileEco, kContextStaticReading));
    CHECK(gov.effectiveCapPercent() == 5);
    CHECK(gov.pauseReason() == kPauseNone);
    CHECK_FALSE(gov.isPaused());
}

TEST_CASE("a low battery is combined with the context cap by MIN")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.batteryPercent = 19;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);             // min(25, 8)
    in.context = kContextStaticReading;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);             // min(12, 8)
    in.context = kContextSettings;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);             // min(8, 8)
    in.profile = kProfileEco;
    in.context = kContextLibraryIdle;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 3);             // min(8, 3)
    in.context = kContextStaticReading;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 3);             // min(5, 3)
}

TEST_CASE("charging or an unknown or high battery does not lower the cap")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.batteryPercent = 5;
    in.charging = true;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
    CHECK(gov.pauseReason() == kPauseNone);
    in.charging = false;
    in.batteryPercent = 100;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
    in.batteryPercent = 250;                            // clamped
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
    in.batteryPercent = -1;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
}

TEST_CASE("battery low rule has a margin: it releases at 23, not at 20")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.batteryPercent = 19;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);
    in.batteryPercent = 20;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);             // still active
    in.batteryPercent = 22;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);
    in.batteryPercent = 23;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);            // released
    in.batteryPercent = 20;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);            // not entered again at 20
    in.batteryPercent = 19;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);
}

TEST_CASE("an unknown battery level keeps the previous battery rule; charging clears it")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.batteryPercent = 15;
    gov.update(in);
    in.batteryPercent = -1;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 8);
    in.charging = true;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
}

TEST_CASE("battery below 10% and not charging pauses, with a margin of 3")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.batteryPercent = 10;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseNone);            // 10% is not below 10%
    in.batteryPercent = 9;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseBatteryCritical);
    CHECK(gov.effectiveCapPercent() == 0);
    in.batteryPercent = 12;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseBatteryCritical); // still inside the margin
    in.batteryPercent = 13;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseNone);
    CHECK(gov.effectiveCapPercent() == 8);             // still below 20: the low cap applies
    in.batteryPercent = 5;
    in.charging = true;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseNone);            // charging lifts it at once
}

TEST_CASE("each pause condition wins over any cap")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    for (int i = 0; i < 6; ++i) {
        GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
        PauseReason expected = kPauseNone;
        switch (i) {
        case 0: in.scrolling = true; expected = kPauseScrolling; break;
        case 1: in.pageTurn = true; expected = kPausePageTurn; break;
        case 2: in.bookOpening = true; expected = kPauseBookOpening; break;
        case 3: in.lowMemory = true; expected = kPauseLowMemory; break;
        case 4: in.lowDisk = true; expected = kPauseLowDisk; break;
        default: in.pauseAll = true; expected = kPauseAll; break;
        }
        gov.update(in);
        CHECK(gov.pauseReason() == expected);
        CHECK(gov.isPaused());
        CHECK(gov.effectiveCapPercent() == 0);
    }
    GovernorInputs bg = inputs(kProfileBalanced, kContextLibraryIdle);
    bg.background = true;
    gov.update(bg);
    CHECK(gov.pauseReason() == kPauseBackground);
}

TEST_CASE("when several pause conditions hold, the reason follows the documented order")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.scrolling = true; in.pageTurn = true; in.bookOpening = true; in.lowDisk = true;
    in.lowMemory = true; in.batteryPercent = 1; in.background = true; in.pauseAll = true;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseAll);
    in.pauseAll = false; gov.update(in);
    CHECK(gov.pauseReason() == kPauseBackground);
    in.background = false; gov.update(in);
    CHECK(gov.pauseReason() == kPauseBatteryCritical);
    in.batteryPercent = -1; in.charging = true; gov.update(in);
    CHECK(gov.pauseReason() == kPauseLowMemory);
    in.lowMemory = false; gov.update(in);
    CHECK(gov.pauseReason() == kPauseLowDisk);
    in.lowDisk = false; gov.update(in);
    CHECK(gov.pauseReason() == kPauseBookOpening);
    in.bookOpening = false; gov.update(in);
    CHECK(gov.pauseReason() == kPausePageTurn);
    in.pageTurn = false; gov.update(in);
    CHECK(gov.pauseReason() == kPauseScrolling);
}

TEST_CASE("a pause waits for update(): the sleep is indefinite, never zero")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.lowDisk = true;
    gov.update(in);
    CHECK(gov.sleepBeforeNextSliceMs() == kSleepIndefinite);
    clock.idle(10 * 1000000ULL);
    CHECK(gov.sleepBeforeNextSliceMs() == kSleepIndefinite);   // time alone does not resume
    in.lowDisk = false;
    gov.update(in);
    CHECK(gov.sleepBeforeNextSliceMs() == 0);
}

TEST_CASE("the idle grace period holds work back after scrolling, then releases")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.scrolling = true;
    gov.update(in);
    clock.idle(2000000);
    in.scrolling = false;                               // the scroll ended now
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseIdleGrace);
    CHECK(gov.effectiveCapPercent() == 0);
    CHECK(gov.sleepBeforeNextSliceMs() == 500);
    clock.idle(200000);
    CHECK(gov.sleepBeforeNextSliceMs() == 300);
    clock.idle(299999);
    CHECK(gov.pauseReason() == kPauseIdleGrace);
    CHECK(gov.sleepBeforeNextSliceMs() == 1);           // rounded up, never 0 while paused
    clock.idle(1);
    CHECK(gov.pauseReason() == kPauseNone);
    CHECK(gov.sleepBeforeNextSliceMs() == 0);
}

TEST_CASE("a new scroll inside the grace period pauses again and restarts the grace")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.pageTurn = true;
    gov.update(in);
    in.pageTurn = false;
    gov.update(in);
    clock.idle(400000);
    in.scrolling = true;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseScrolling);
    clock.idle(100000);
    in.scrolling = false;
    gov.update(in);
    CHECK(gov.sleepBeforeNextSliceMs() == 500);         // a full grace again
}

TEST_CASE("a foreground return also waits out the grace period; memory and disk do not")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.setIdleGraceMs(1000);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.background = true;
    gov.update(in);
    in.background = false;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseIdleGrace);
    CHECK(gov.sleepBeforeNextSliceMs() == 1000);
    clock.idle(1000000);
    CHECK(gov.pauseReason() == kPauseNone);

    in.lowMemory = true;
    gov.update(in);
    in.lowMemory = false;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseNone);             // released at once
}

TEST_CASE("a zero grace period releases at once")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.setIdleGraceMs(0);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    in.scrolling = true;
    gov.update(in);
    in.scrolling = false;
    gov.update(in);
    CHECK(gov.pauseReason() == kPauseNone);
}

TEST_CASE("the first slice may start at once")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    CHECK(gov.sleepBeforeNextSliceMs() == 0);
}

TEST_CASE("sleep after a slice keeps the duty at the cap")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));   // 25%
    // 10 ms of CPU at 25% needs a 40 ms period: 30 ms of sleep.
    CHECK(runSlice(&gov, &clock, 10000) == 30);
    CHECK(gov.lastSliceCpuMicros() == 10000);
    clock.idle(10000);
    CHECK(gov.sleepBeforeNextSliceMs() == 20);
    clock.idle(20000);
    CHECK(gov.sleepBeforeNextSliceMs() == 0);

    gov.update(inputs(kProfileEco, kContextStaticReading));      // 5%
    CHECK(gov.sleepBeforeNextSliceMs() == 160);                  // the same slice now needs 200 ms
    CHECK(runSlice(&gov, &clock, 10000) == 190);                 // period 200 ms
}

TEST_CASE("a lower cap lengthens a sleep that is already running")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    CHECK(runSlice(&gov, &clock, 10000) == 30);
    gov.update(inputs(kProfileBalanced, kContextSettings));      // 8%: period 125 ms
    CHECK(gov.sleepBeforeNextSliceMs() == 115);
}

TEST_CASE("wall time spent waiting inside the slice counts towards the period")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    gov.beginSlice();
    clock.burn(5000);          // 5 ms CPU
    clock.idle(15000);         // 15 ms blocked on I/O
    gov.endSlice();
    // period = 5 ms * 100 / 25 = 20 ms: already elapsed, so only the minimum gap applies.
    CHECK(gov.sleepBeforeNextSliceMs() == kMinSleepMs);
}

TEST_CASE("a non-sliceable section is accounted after the fact and lengthens the next sleep")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextStaticReading)); // 12%
    CHECK(gov.sliceMicros() == kDefaultSliceMicros);
    CHECK(gov.overshootCount() == 0);
    // A 600 ms libmobi parse cannot be cut.
    const unsigned long sleep = runSlice(&gov, &clock, 600000);
    CHECK(sleep == 4400);                                         // 600 ms / 0.12 = 5000 ms period
    CHECK(gov.overshootCount() == 1);
    CHECK(gov.lastOvershootMicros() == 590000);
    CHECK(gov.maxOvershootMicros() == 590000);
    runSlice(&gov, &clock, 8000);                                 // an ordinary slice
    CHECK(gov.overshootCount() == 1);
    CHECK(gov.lastOvershootMicros() == 0);
    CHECK(gov.maxOvershootMicros() == 590000);                    // the maximum is kept
}

TEST_CASE("a slice at exactly the planned length is not an overshoot")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.setSliceMicros(5000);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    runSlice(&gov, &clock, 5000);
    CHECK(gov.overshootCount() == 0);
    runSlice(&gov, &clock, 5001);
    CHECK(gov.overshootCount() == 1);
    CHECK(gov.lastOvershootMicros() == 1);
    gov.setSliceMicros(0);
    CHECK(gov.sliceMicros() == 1);
}

TEST_CASE("no busy wait: a slice with no CPU still leaves a gap, for every profile and context")
{
    const GovernorProfile profiles[2] = { kProfileBalanced, kProfileEco };
    const GovernorContext contexts[3] = { kContextLibraryIdle, kContextStaticReading,
                                          kContextSettings };
    for (int p = 0; p < 2; ++p) {
        for (int c = 0; c < 3; ++c) {
            for (int battery = 0; battery < 2; ++battery) {
                FakeClock clock;
                ResourceGovernor gov(&clock);
                GovernorInputs in = inputs(profiles[p], contexts[c]);
                in.batteryPercent = battery ? 15 : 80;
                gov.update(in);
                CHECK(runSlice(&gov, &clock, 0) >= kMinSleepMs);
                CHECK(runSlice(&gov, &clock, 1) >= kMinSleepMs);
                CHECK(runSlice(&gov, &clock, 500000) > kMinSleepMs);
            }
        }
    }
}

TEST_CASE("a simulated worker never exceeds the cap over ten seconds")
{
    const GovernorProfile profiles[2] = { kProfileBalanced, kProfileEco };
    const GovernorContext contexts[3] = { kContextLibraryIdle, kContextStaticReading,
                                          kContextSettings };
    for (int p = 0; p < 2; ++p) {
        for (int c = 0; c < 3; ++c) {
            FakeClock clock;
            ResourceGovernor gov(&clock);
            gov.update(inputs(profiles[p], contexts[c]));
            const unsigned long long end = clock.wall + 10000000ULL;
            while (clock.wall < end) {
                const unsigned long sleep = gov.sleepBeforeNextSliceMs();
                if (sleep > 0) {
                    clock.idle(static_cast<unsigned long long>(sleep) * 1000);
                }
                gov.beginSlice();
                clock.burn(10000);
                gov.endSlice();
            }
            const int cap = contextCapPercent(profiles[p], contexts[c]);
            // measured duty is in 1/1000 of a core; one slice of rounding slack
            CHECK(gov.measuredDutyPermille() <= static_cast<unsigned long>(cap * 10 + 12));
            CHECK(gov.measuredDutyPermille() >= static_cast<unsigned long>(cap * 10 - 12));
        }
    }
}

TEST_CASE("duty and totals are reported for the debug export")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    CHECK(gov.measuredDutyPermille() == 0);
    CHECK(gov.totalCpuMicros() == 0);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    gov.beginSlice();
    clock.burn(10000);
    gov.endSlice();
    CHECK(gov.totalCpuMicros() == 10000);
    CHECK(gov.measuredDutyPermille() == 1000);           // one slice: 10 ms CPU in 10 ms
    clock.idle(30000);
    gov.beginSlice();
    gov.endSlice();                                      // empty slice 30 ms later
    CHECK(gov.measuredDutyPermille() == 250);            // 10 ms CPU in 40 ms
}

TEST_CASE("endSlice without beginSlice changes nothing; a clock that steps back counts as zero")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    gov.endSlice();
    CHECK(gov.totalCpuMicros() == 0);
    CHECK(gov.sleepBeforeNextSliceMs() == 0);

    gov.beginSlice();
    clock.wall -= 500;
    clock.cpu = 0;                                       // below the value at the start
    gov.endSlice();
    CHECK(gov.lastSliceCpuMicros() == 0);
    CHECK(gov.sleepBeforeNextSliceMs() <= 2);            // bounded, no huge value from a bad clock
}

TEST_CASE("huge CPU values do not overflow the period or the totals")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileEco, kContextStaticReading));
    gov.beginSlice();
    clock.wall += static_cast<unsigned long long>(-1) / 4;
    clock.cpu += static_cast<unsigned long long>(-1) / 2;
    gov.endSlice();
    const unsigned long sleep = gov.sleepBeforeNextSliceMs();
    CHECK(sleep > 0);
    CHECK(sleep != kSleepIndefinite);                    // a long sleep, not the "wait" marker
    gov.beginSlice();
    clock.cpu += static_cast<unsigned long long>(-1) / 2;
    gov.endSlice();
    CHECK(gov.totalCpuMicros() > 0);
    CHECK(gov.measuredDutyPermille() > 0);
}

TEST_CASE("threads that run together share the cap (never below 1%)")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    GovernorInputs in = inputs(kProfileBalanced, kContextLibraryIdle);
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 25);
    in.shareCount = 2;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 12);              // 25 / 2
    in.profile = kProfileEco;
    in.context = kContextSettings;                       // 5% cap
    in.shareCount = 8;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 1);               // floor
    in.shareCount = 0;                                   // below 1 counts as 1
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 5);
    in.shareCount = 2;
    in.pauseAll = true;
    gov.update(in);
    CHECK(gov.effectiveCapPercent() == 0);               // a pause still wins
}


TEST_CASE("a slice's accounted CPU is bounded when a maximum is set (wall-clock safety net)")
{
    FakeClock clock;
    ResourceGovernor gov(&clock);
    gov.update(inputs(kProfileBalanced, kContextLibraryIdle));
    gov.setMaxSliceCpuMicros(4 * kDefaultSliceMicros);
    gov.beginSlice();
    clock.burn(60ULL * 1000000ULL);                      // a slice that spanned a 60 s wait
    gov.endSlice();
    CHECK(gov.lastSliceCpuMicros() == 4 * kDefaultSliceMicros);
    CHECK(gov.totalCpuMicros() == 4 * kDefaultSliceMicros);
    CHECK(gov.sleepBeforeNextSliceMs() == kMinSleepMs);  // the 60 s are long past: only the minimum gap

    gov.beginSlice();
    clock.burn(5000);                                    // below the bound: unchanged
    gov.endSlice();
    CHECK(gov.lastSliceCpuMicros() == 5000);

    gov.setMaxSliceCpuMicros(0);                         // 0 = no bound
    gov.beginSlice();
    clock.burn(1000000);
    gov.endSlice();
    CHECK(gov.lastSliceCpuMicros() == 1000000);
}

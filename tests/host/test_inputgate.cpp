#include "doctest.h"

#include "core/inputgate.h"

using namespace berryreader::core;

TEST_CASE("the first press is accepted")
{
    InputGate gate;
    CHECK(gate.press(1, 0));
}

TEST_CASE("a held key repeats only every repeat interval")
{
    InputGate gate;
    CHECK(gate.press(1, 1000));
    // Auto-repeat events every 30 ms are dropped.
    CHECK_FALSE(gate.press(1, 1030));
    CHECK_FALSE(gate.press(1, 1060));
    CHECK_FALSE(gate.press(1, 1000 + kInputRepeatMs - 1));
    CHECK(gate.press(1, 1000 + kInputRepeatMs));
    CHECK_FALSE(gate.press(1, 1000 + kInputRepeatMs + 30));
}

TEST_CASE("after a release the next press only waits for the minimum gap")
{
    InputGate gate;
    CHECK(gate.press(1, 1000));
    gate.release(1);
    CHECK_FALSE(gate.press(1, 1000 + kInputMinGapMs - 1));
    gate.release(1);
    CHECK(gate.press(1, 1000 + kInputMinGapMs));
}

TEST_CASE("a doubled event from another source inside the minimum gap is dropped")
{
    InputGate gate;
    CHECK(gate.tap(2, 500));
    CHECK_FALSE(gate.tap(3, 520));
    CHECK(gate.tap(3, 500 + kInputMinGapMs));
}

TEST_CASE("tap never leaves the source held")
{
    InputGate gate;
    CHECK(gate.tap(2, 0));
    // Not held, so the shorter minimum gap applies, not the repeat interval.
    CHECK(gate.tap(2, kInputMinGapMs));
}

TEST_CASE("a clock that goes backwards does not block input for good")
{
    InputGate gate;
    CHECK(gate.tap(1, 5000));
    CHECK(gate.tap(1, 100));
    CHECK_FALSE(gate.tap(1, 150));
}

TEST_CASE("reset forgets held keys and the last time")
{
    InputGate gate;
    CHECK(gate.press(1, 1000));
    CHECK_FALSE(gate.press(1, 1010));
    gate.reset();
    CHECK(gate.press(1, 1011));
}

TEST_CASE("custom intervals are honoured")
{
    InputGate gate(10, 20);
    CHECK(gate.press(1, 0));
    CHECK_FALSE(gate.press(1, 19));
    CHECK(gate.press(1, 20));
    gate.release(1);
    CHECK(gate.press(1, 30));
}

TEST_CASE("a source is held from its press until its release or a reset")
{
    InputGate gate;
    CHECK_FALSE(gate.isHeld(1));
    gate.press(1, 1000);
    CHECK(gate.isHeld(1));
    CHECK_FALSE(gate.isHeld(2));
    // A press the gate throttles still marks the key as held (it is physically down).
    gate.press(2, 1001);
    CHECK(gate.isHeld(2));
    gate.release(1);
    CHECK_FALSE(gate.isHeld(1));
    gate.reset();
    CHECK_FALSE(gate.isHeld(2));
    // A tap is a press and a release: never held afterwards.
    gate.tap(3, 5000);
    CHECK_FALSE(gate.isHeld(3));
}

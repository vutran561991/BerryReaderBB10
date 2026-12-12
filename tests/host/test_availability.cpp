// Availability, display state, openable rule (missing never deletes).
#include "doctest.h"

#include "core/availability.h"

using namespace berryreader::core;

TEST_CASE("a present, readable file of the registered size is available")
{
    CHECK(evaluateAvailability(true, true, 1000, 1000) == kAvailable);
    CHECK(evaluateAvailability(true, true, 0, 0) == kAvailable);
    CHECK(isAvailable(kAvailable));
}

TEST_CASE("a missing or unreadable file is unavailable whatever the sizes say")
{
    CHECK(evaluateAvailability(false, false, 1000, 1000) == kUnavailableMissing);
    CHECK(evaluateAvailability(false, true, 1000, 1000) == kUnavailableMissing);
    CHECK(evaluateAvailability(true, false, 1000, 1000) == kUnavailableMissing);
    CHECK_FALSE(isAvailable(kUnavailableMissing));
}

TEST_CASE("a size change is reported as changed, also at the 64-bit limits")
{
    CHECK(evaluateAvailability(true, true, 1000, 1001) == kUnavailableChanged);
    CHECK(evaluateAvailability(true, true, 1000, 0) == kUnavailableChanged);
    const unsigned long long big = static_cast<unsigned long long>(-1);
    CHECK(evaluateAvailability(true, true, big, big) == kAvailable);
    CHECK(evaluateAvailability(true, true, big, big - 1) == kUnavailableChanged);
    CHECK_FALSE(isAvailable(kUnavailableChanged));
}

TEST_CASE("display state follows the book state when the file is available")
{
    CHECK(displayStateFor(kBookReady, kAvailable) == kDisplayReady);
    CHECK(displayStateFor(kBookQueued, kAvailable) == kDisplayQueued);
    CHECK(displayStateFor(kBookProcessing, kAvailable) == kDisplayProcessing);
    CHECK(displayStateFor(kBookPaused, kAvailable) == kDisplayPaused);
    CHECK(displayStateFor(kBookFailed, kAvailable) == kDisplayFailed);
}

TEST_CASE("not available wins over every book state")
{
    const BookState states[5] = { kBookReady, kBookQueued, kBookProcessing, kBookPaused,
                                  kBookFailed };
    for (int i = 0; i < 5; ++i) {
        CHECK(displayStateFor(states[i], kUnavailableMissing) == kDisplayNotAvailable);
        CHECK(displayStateFor(states[i], kUnavailableChanged) == kDisplayNotAvailable);
    }
}

TEST_CASE("only READY, available and a valid active generation is openable")
{
    CHECK(isOpenable(kBookReady, kAvailable, true));
    CHECK_FALSE(isOpenable(kBookReady, kAvailable, false));
    CHECK_FALSE(isOpenable(kBookReady, kUnavailableMissing, true));
    CHECK_FALSE(isOpenable(kBookReady, kUnavailableChanged, true));
    const BookState others[4] = { kBookQueued, kBookProcessing, kBookPaused, kBookFailed };
    for (int i = 0; i < 4; ++i) {
        CHECK_FALSE(isOpenable(others[i], kAvailable, true));
    }
}

TEST_CASE("a book becomes READY and openable again when its file returns")
{
    // The stored state never changed while the file was gone.
    CHECK_FALSE(isOpenable(kBookReady, evaluateAvailability(false, false, 10, 0), true));
    CHECK(isOpenable(kBookReady, evaluateAvailability(true, true, 10, 10), true));
}

TEST_CASE("tap actions: open, message, or ask to delete")
{
    CHECK(tapActionFor(kDisplayReady) == kTapOpen);
    CHECK(tapActionFor(kDisplayNotAvailable) == kTapAskDelete);
    CHECK(tapActionFor(kDisplayQueued) == kTapMessage);
    CHECK(tapActionFor(kDisplayProcessing) == kTapMessage);
    CHECK(tapActionFor(kDisplayPaused) == kTapMessage);
    CHECK(tapActionFor(kDisplayFailed) == kTapMessage);
}

TEST_CASE("an unavailable book gets no job started and nothing is ever deleted by itself")
{
    CHECK(mayStartJob(kAvailable));
    CHECK_FALSE(mayStartJob(kUnavailableMissing));
    CHECK_FALSE(mayStartJob(kUnavailableChanged));
    CHECK_FALSE(mayAutoDelete(kAvailable));
    CHECK_FALSE(mayAutoDelete(kUnavailableMissing));
    CHECK_FALSE(mayAutoDelete(kUnavailableChanged));
}

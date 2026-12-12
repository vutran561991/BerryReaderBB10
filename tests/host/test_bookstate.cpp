#include "doctest.h"

#include <string>

#include "core/bookstate.h"

using namespace berryreader::core;

TEST_CASE("book state names round trip")
{
    const BookState all[] = { kBookQueued, kBookProcessing, kBookReady, kBookPaused, kBookFailed };
    for (int i = 0; i < 5; ++i) {
        bool known = false;
        CHECK(parseBookState(bookStateName(all[i]), &known) == all[i]);
        CHECK(known);
    }
    CHECK(std::string(bookStateName(kBookReady)) == "READY");
    CHECK(std::string(bookStateName(kBookQueued)) == "QUEUED");
}

TEST_CASE("an unknown book state parses as FAILED and is reported")
{
    bool known = true;
    CHECK(parseBookState("", &known) == kBookFailed);
    CHECK(!known);
    known = true;
    CHECK(parseBookState("ready", &known) == kBookFailed);
    CHECK(!known);
    CHECK(parseBookState("NOPE", 0) == kBookFailed);
}

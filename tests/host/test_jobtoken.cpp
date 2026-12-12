// Job tokens, the late-result rule and the staging folder name.
#include "doctest.h"

#include <string>

#include "core/jobtoken.h"

using namespace berryreader::core;

namespace {
const char *kBook = "0123abcd-4567-89ab-cdef-0123456789ab";
}

TEST_CASE("a default token is not issued; a token with a zero part is not issued")
{
    CHECK_FALSE(isIssuedToken(JobToken()));
    CHECK_FALSE(isIssuedToken(JobToken(0, 5)));
    CHECK_FALSE(isIssuedToken(JobToken(5, 0)));
    CHECK(isIssuedToken(JobToken(1, 1)));
}

TEST_CASE("tokens compare by both parts")
{
    CHECK(JobToken(3, 4) == JobToken(3, 4));
    CHECK(JobToken(3, 4) != JobToken(3, 5));
    CHECK(JobToken(3, 4) != JobToken(2, 4));
}

TEST_CASE("the run sequence wraps to 1 and never to 0")
{
    CHECK(nextRunSequence(0) == 1);
    CHECK(nextRunSequence(1) == 2);
    CHECK(nextRunSequence(static_cast<unsigned long>(-1)) == 1);
    CHECK(nextRunSequence(static_cast<unsigned long>(-1) - 1) == static_cast<unsigned long>(-1));
}

TEST_CASE("an old token is rejected for update, delete and restart")
{
    const JobToken current(7, 3);
    const JobToken old(7, 2);
    const TokenOperation ops[3] = { kTokenUpdate, kTokenDelete, kTokenRestart };
    for (int i = 0; i < 3; ++i) {
        CHECK(checkToken(true, current, current, ops[i]) == kTokenAccepted);
        CHECK(checkToken(true, current, old, ops[i]) == kTokenStale);
        CHECK(checkToken(true, current, JobToken(8, 3), ops[i]) == kTokenStale);
    }
}

TEST_CASE("a deleted job or an empty token finds no job")
{
    const JobToken current(7, 3);
    CHECK(checkToken(false, current, current, kTokenUpdate) == kTokenNoJob);
    CHECK(checkToken(true, current, JobToken(), kTokenUpdate) == kTokenNoJob);
}

TEST_CASE("staging folder names round trip")
{
    const std::string name = stagingFolderName(kBook, JobToken(12, 345));
    CHECK(name == std::string(kBook) + "-j12s345");
    std::string book;
    JobToken token;
    CHECK(parseStagingFolderName(name, &book, &token));
    CHECK(book == kBook);
    CHECK(token == JobToken(12, 345));
    CHECK(parseStagingFolderName(name, 0, 0));
}

TEST_CASE("the largest counters round trip")
{
    const unsigned long big = static_cast<unsigned long>(-1);
    const std::string name = stagingFolderName(kBook, JobToken(big, big));
    std::string book;
    JobToken token;
    CHECK(parseStagingFolderName(name, &book, &token));
    CHECK(token == JobToken(big, big));
}

TEST_CASE("a bad book id or token gives no staging name")
{
    CHECK(stagingFolderName("not-a-uuid", JobToken(1, 1)).empty());
    CHECK(stagingFolderName(kBook, JobToken()).empty());
}

TEST_CASE("foreign or malformed staging names are not parsed")
{
    std::string book = "keep";
    JobToken token(9, 9);
    const std::string id = kBook;
    const char *bad[] = { "", "tmp", "bbif-abc", "x-j1s1" };
    for (int i = 0; i < 4; ++i) {
        CHECK_FALSE(parseStagingFolderName(bad[i], &book, &token));
    }
    CHECK_FALSE(parseStagingFolderName(id, &book, &token));               // no job part
    CHECK_FALSE(parseStagingFolderName(id + "-j1", &book, &token));       // no sequence
    CHECK_FALSE(parseStagingFolderName(id + "-j1s", &book, &token));      // empty sequence
    CHECK_FALSE(parseStagingFolderName(id + "-js1", &book, &token));      // empty job id
    CHECK_FALSE(parseStagingFolderName(id + "-j1s1x", &book, &token));    // trailing text
    CHECK_FALSE(parseStagingFolderName(id + "-j0s1", &book, &token));     // zero job id
    CHECK_FALSE(parseStagingFolderName(id + "-j1s0", &book, &token));     // zero sequence
    CHECK_FALSE(parseStagingFolderName(id + "_j1s1", &book, &token));     // wrong separator
    CHECK_FALSE(parseStagingFolderName(id + "-j99999999999999999999999s1", &book, &token));  // overflow
    CHECK_FALSE(parseStagingFolderName("zzzzzzzz-4567-89ab-cdef-0123456789ab-j1s1", &book, &token));
    CHECK(book == "keep");
    CHECK(token == JobToken(9, 9));
}

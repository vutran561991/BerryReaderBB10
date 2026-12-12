#include "doctest.h"

#include <string>

#include "core/requestpacing.h"

using namespace berryreader::core;

TEST_CASE("pacing: at most one request per second")
{
    CHECK(delayBeforeNextRequest(-1, 5000) == 0);
    CHECK(delayBeforeNextRequest(5000, 5000) == 1000);
    CHECK(delayBeforeNextRequest(5000, 5400) == 600);
    CHECK(delayBeforeNextRequest(5000, 5999) == 1);
    CHECK(delayBeforeNextRequest(5000, 6000) == 0);
    CHECK(delayBeforeNextRequest(5000, 90000) == 0);
    CHECK(delayBeforeNextRequest(5000, 4000) == 1000);   // clock went back
}

TEST_CASE("pacing: Retry-After in seconds only")
{
    long long s = -1;
    CHECK(parseRetryAfterSeconds("120", &s));
    CHECK(s == 120);
    CHECK(parseRetryAfterSeconds(" 7\t", &s));
    CHECK(s == 7);
    CHECK(parseRetryAfterSeconds("0", &s));
    CHECK(s == 0);
    s = -1;
    CHECK_FALSE(parseRetryAfterSeconds("", &s));
    CHECK_FALSE(parseRetryAfterSeconds("   ", &s));
    CHECK_FALSE(parseRetryAfterSeconds("Wed, 21 Oct 2015 07:28:00 GMT", &s));
    CHECK_FALSE(parseRetryAfterSeconds("-5", &s));
    CHECK_FALSE(parseRetryAfterSeconds("1.5", &s));
    CHECK_FALSE(parseRetryAfterSeconds("86401", &s));       // over a day
    CHECK_FALSE(parseRetryAfterSeconds("9999999999", &s));  // too long
    CHECK(s == -1);
    CHECK(parseRetryAfterSeconds("86400", &s));
}

TEST_CASE("pacing: HTTP status classes")
{
    CHECK(classifyHttpStatus(200) == kHttpOk);
    CHECK(classifyHttpStatus(301) == kHttpRedirect);
    CHECK(classifyHttpStatus(302) == kHttpRedirect);
    CHECK(classifyHttpStatus(303) == kHttpRedirect);
    CHECK(classifyHttpStatus(307) == kHttpRedirect);
    CHECK(classifyHttpStatus(308) == kHttpRedirect);
    CHECK(classifyHttpStatus(404) == kHttpNotFound);
    CHECK(classifyHttpStatus(410) == kHttpNotFound);
    CHECK(classifyHttpStatus(429) == kHttpRateLimited);
    CHECK(classifyHttpStatus(503) == kHttpRateLimited);
    CHECK(classifyHttpStatus(500) == kHttpServerError);
    CHECK(classifyHttpStatus(502) == kHttpServerError);
    CHECK(classifyHttpStatus(599) == kHttpServerError);
    CHECK(classifyHttpStatus(204) == kHttpFailed);
    CHECK(classifyHttpStatus(304) == kHttpFailed);
    CHECK(classifyHttpStatus(400) == kHttpFailed);
    CHECK(classifyHttpStatus(403) == kHttpFailed);
    CHECK(classifyHttpStatus(0) == kHttpFailed);
    CHECK(classifyHttpStatus(600) == kHttpFailed);
}

TEST_CASE("pacing: 429 honours Retry-After, bounded")
{
    RetryDecision d = decideRetry(kHttpRateLimited, 1, 3);
    CHECK(d.retry);
    CHECK(d.delayMs == 3000);
    d = decideRetry(kHttpRateLimited, 1, 0);
    CHECK(d.retry);
    CHECK(d.delayMs == kMinRequestIntervalMs);   // never sooner than the pacing
    d = decideRetry(kHttpRateLimited, 1, 30);
    CHECK(d.retry);
    CHECK(d.delayMs == 30000);
    d = decideRetry(kHttpRateLimited, 1, 31);
    CHECK_FALSE(d.retry);                        // longer than we wait: ends, delay kept for the message
    CHECK(d.delayMs == 31000);
    d = decideRetry(kHttpRateLimited, kMaxRetries, 2);
    CHECK(d.retry);
    d = decideRetry(kHttpRateLimited, kMaxRetries + 1, 2);
    CHECK_FALSE(d.retry);                        // retries used up
}

TEST_CASE("pacing: 429 without Retry-After backs off exponentially")
{
    CHECK(decideRetry(kHttpRateLimited, 1, -1).delayMs == 5000);
    CHECK(decideRetry(kHttpRateLimited, 2, -1).delayMs == 10000);
    CHECK(decideRetry(kHttpRateLimited, 2, -1).retry);
    CHECK_FALSE(decideRetry(kHttpRateLimited, 3, -1).retry);
    CHECK(decideRetry(kHttpRateLimited, 20, -1).delayMs > kMaxRetryDelayMs);   // no overflow, bounded loop
}

TEST_CASE("pacing: server errors retry once, other answers never")
{
    RetryDecision d = decideRetry(kHttpServerError, 1, -1);
    CHECK(d.retry);
    CHECK(d.delayMs == kServerErrorRetryDelayMs);
    CHECK_FALSE(decideRetry(kHttpServerError, 2, -1).retry);
    CHECK_FALSE(decideRetry(kHttpOk, 1, 5).retry);
    CHECK_FALSE(decideRetry(kHttpNotFound, 1, 5).retry);
    CHECK_FALSE(decideRetry(kHttpFailed, 1, 5).retry);
    CHECK_FALSE(decideRetry(kHttpRedirect, 1, 5).retry);
    CHECK(decideRetry(kHttpFailed, 1, 5).delayMs == 0);
}

TEST_CASE("pacing: declared and received size caps")
{
    CHECK_FALSE(declaredSizeExceeds("", 100));
    CHECK_FALSE(declaredSizeExceeds("100", 100));
    CHECK(declaredSizeExceeds("101", 100));
    CHECK_FALSE(declaredSizeExceeds("abc", 100));
    CHECK_FALSE(declaredSizeExceeds("1 0", 100));
    CHECK(declaredSizeExceeds("9999999999999999999999", kMaxJsonResponseBytes));
    CHECK(isWithinSizeCap(0, 10));
    CHECK(isWithinSizeCap(10, 10));
    CHECK_FALSE(isWithinSizeCap(11, 10));
    CHECK_FALSE(isWithinSizeCap(-1, 10));
}

TEST_CASE("pacing: cache freshness")
{
    const long long t = 1700000000;
    CHECK(isCacheEntryFresh(t, t, false));
    CHECK(isCacheEntryFresh(t, t + kCacheFoundTtlSeconds - 1, false));
    CHECK_FALSE(isCacheEntryFresh(t, t + kCacheFoundTtlSeconds, false));
    CHECK(isCacheEntryFresh(t, t + kCacheNotFoundTtlSeconds - 1, true));
    CHECK_FALSE(isCacheEntryFresh(t, t + kCacheNotFoundTtlSeconds, true));
    CHECK_FALSE(isCacheEntryFresh(t, t - 1, false));   // clock went back
    CHECK_FALSE(isCacheEntryFresh(0, t, false));
}

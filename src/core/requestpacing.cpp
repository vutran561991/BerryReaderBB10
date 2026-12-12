#include "requestpacing.h"

namespace berryreader {
namespace core {

long long delayBeforeNextRequest(long long lastStartMs, long long nowMs)
{
    if (lastStartMs < 0) {
        return 0;
    }
    const long long elapsed = nowMs - lastStartMs;
    if (elapsed < 0) {
        return kMinRequestIntervalMs;   // a clock that went back: wait a full interval
    }
    return elapsed >= kMinRequestIntervalMs ? 0 : kMinRequestIntervalMs - elapsed;
}

bool parseRetryAfterSeconds(const std::string &header, long long *seconds)
{
    std::size_t begin = 0;
    std::size_t end = header.size();
    while (begin < end && (header[begin] == ' ' || header[begin] == '\t')) {
        ++begin;
    }
    while (end > begin && (header[end - 1] == ' ' || header[end - 1] == '\t')) {
        --end;
    }
    if (begin == end || end - begin > 9) {
        return false;
    }
    long long value = 0;
    for (std::size_t i = begin; i < end; ++i) {
        const char c = header[i];
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    if (value > 24LL * 3600) {
        return false;
    }
    *seconds = value;
    return true;
}

HttpOutcome classifyHttpStatus(int status)
{
    switch (status) {
    case 200:
        return kHttpOk;
    case 301:
    case 302:
    case 303:
    case 307:
    case 308:
        return kHttpRedirect;
    case 404:
    case 410:
        return kHttpNotFound;
    case 429:
    case 503:
        return kHttpRateLimited;
    default:
        break;
    }
    return (status >= 500 && status <= 599) ? kHttpServerError : kHttpFailed;
}

RetryDecision decideRetry(HttpOutcome outcome, int attempts, long long retryAfterSeconds)
{
    RetryDecision decision;
    if (outcome == kHttpServerError) {
        decision.retry = attempts <= 1;
        decision.delayMs = decision.retry ? kServerErrorRetryDelayMs : 0;
        return decision;
    }
    if (outcome != kHttpRateLimited) {
        return decision;
    }
    long long delay = 0;
    if (retryAfterSeconds >= 0) {
        delay = retryAfterSeconds * 1000;
    } else {
        delay = kDefaultRetryDelayMs;
        for (int i = 1; i < attempts && delay <= kMaxRetryDelayMs; ++i) {
            delay *= 2;
        }
    }
    if (delay < kMinRequestIntervalMs) {
        delay = kMinRequestIntervalMs;
    }
    decision.delayMs = delay;
    decision.retry = attempts <= kMaxRetries && delay <= kMaxRetryDelayMs;
    return decision;
}

bool declaredSizeExceeds(const std::string &contentLength, long long cap)
{
    if (contentLength.empty()) {
        return false;
    }
    long long value = 0;
    for (std::size_t i = 0; i < contentLength.size(); ++i) {
        const char c = contentLength[i];
        if (c < '0' || c > '9') {
            return false;
        }
        if (i >= 18) {
            return true;   // more than 18 digits: certainly larger than any cap
        }
        value = value * 10 + (c - '0');
    }
    return value > cap;
}

bool isWithinSizeCap(long long received, long long cap)
{
    return received >= 0 && received <= cap;
}

bool isCacheEntryFresh(long long fetchedAt, long long now, bool notFound)
{
    if (fetchedAt <= 0 || now < fetchedAt) {
        return false;
    }
    const long long ttl = notFound ? kCacheNotFoundTtlSeconds : kCacheFoundTtlSeconds;
    return now - fetchedAt < ttl;
}

} // namespace core
} // namespace berryreader

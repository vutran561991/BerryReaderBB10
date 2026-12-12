#ifndef BERRYREADER_CORE_REQUESTPACING_H
#define BERRYREADER_CORE_REQUESTPACING_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

namespace berryreader {
namespace core {

/*
 * Network limits of the Open Library lookup. The platform code
 * asks these functions what to do; it never decides a delay, a retry or a size on its own.
 * Numbers marked [GUESS] are tuned from device logs.
 */

/** At most one request per second (Open Library's limit for requests without a contact address). */
const long long kMinRequestIntervalMs = 1000;
/** Total time one request may take, connect to last byte [GUESS: 15 s on a phone network]. */
const int kRequestTimeoutMs = 15000;
/** Largest JSON response read [GUESS: a 10-result search with the chosen fields is about 5 KB]. */
const long long kMaxJsonResponseBytes = 512 * 1024;
/** Largest cover image read [GUESS: a -M cover is 10 to 100 KB]. */
const long long kMaxCoverResponseBytes = 2 * 1024 * 1024;
/** Retries of one request after a 429 or a server error. */
const int kMaxRetries = 2;
/** Longest wait before a retry; a server asking for longer ends the lookup instead. */
const long long kMaxRetryDelayMs = 30000;
/** Wait after a 429 without a usable Retry-After, doubled per retry. */
const long long kDefaultRetryDelayMs = 5000;
/** Wait before retrying after a 5xx other than 503 (once only). */
const long long kServerErrorRetryDelayMs = 2000;
/** Redirects followed for one request (the ISBN endpoint answers with one). */
const int kMaxRedirects = 3;

/**
 * Milliseconds to wait before a request may start, given when the previous one started
 * (`lastStartMs` < 0: none yet) and the time now (same monotonic clock). 0 means "now".
 */
long long delayBeforeNextRequest(long long lastStartMs, long long nowMs);

/**
 * Reads a Retry-After header in its delta-seconds form ("120"; spaces around it allowed).
 * The HTTP-date form and anything else is refused (false), and the default backoff applies.
 * Values above one day are refused too.
 */
bool parseRetryAfterSeconds(const std::string &header, long long *seconds);

/** What an HTTP status means for the lookup. */
enum HttpOutcome {
    kHttpOk,           ///< 200
    kHttpRedirect,     ///< 301, 302, 303, 307, 308
    kHttpNotFound,     ///< 404 (also 410): no such ISBN; not an error
    kHttpRateLimited,  ///< 429, and 503 (Open Library sends it when overloaded)
    kHttpServerError,  ///< other 5xx
    kHttpFailed        ///< anything else (4xx, 1xx, 204, ...)
};

/** Maps a status code to an HttpOutcome. */
HttpOutcome classifyHttpStatus(int status);

/** Whether to send a request again, and after how long. */
struct RetryDecision {
    RetryDecision() : retry(false), delayMs(0) {}
    bool retry;
    /** The wait before the retry; when retry is false and the server asked to wait, that wait (for the message). */
    long long delayMs;
};

/**
 * Decides a retry after an answer. `attempts` is the number of times the request was already
 * sent (1 after the first answer).
 *  - kHttpRateLimited: retried while attempts <= kMaxRetries, after Retry-After seconds when the
 *    server gave them (`retryAfterSeconds` >= 0), else after kDefaultRetryDelayMs doubled per
 *    attempt; never sooner than kMinRequestIntervalMs. A wait above kMaxRetryDelayMs is not
 *    retried (the lookup ends and the user is told how long to wait).
 *  - kHttpServerError: retried once after kServerErrorRetryDelayMs.
 *  - anything else: not retried.
 */
RetryDecision decideRetry(HttpOutcome outcome, int attempts, long long retryAfterSeconds);

/**
 * True when a response whose Content-Length header is `contentLength` would be larger than
 * `cap`: it is refused before any byte is read. A missing or unreadable header returns false
 * (the size is then checked while reading).
 */
bool declaredSizeExceeds(const std::string &contentLength, long long cap);

/** True when `received` bytes are still within `cap` (checked after every read). */
bool isWithinSizeCap(long long received, long long cap);

/** Cached answers: a found result is kept 7 days, a "not found" 1 day [GUESS]. */
const long long kCacheFoundTtlSeconds = 7LL * 24 * 3600;
const long long kCacheNotFoundTtlSeconds = 24LL * 3600;
/** Entries kept in the cache table; older ones are removed after each store [GUESS]. */
const int kMaxCacheEntries = 64;

/** True when an entry stored at `fetchedAt` (Unix seconds) can still be used at `now`. A clock that went back counts as stale. */
bool isCacheEntryFresh(long long fetchedAt, long long now, bool notFound);

} // namespace core
} // namespace berryreader

#endif

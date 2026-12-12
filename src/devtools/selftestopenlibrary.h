#ifndef BERRYREADER_DEVTOOLS_SELFTESTOPENLIBRARY_H
#define BERRYREADER_DEVTOOLS_SELFTESTOPENLIBRARY_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * "Open Library limits" (no real network): OpenLibraryClient against FakeHttpServer on
 * 127.0.0.1. Checks that a 429 with Retry-After is retried after that wait and then succeeds,
 * that a 429 asking for longer than the limit ends as "busy" with the wait, that a server that
 * never answers ends as a timeout, that a declared or streamed body over the cap is refused,
 * that two requests are at least one second apart, that a redirect to another host is refused,
 * and that the app's own URL policy sends nothing to a host other than openlibrary.org.
 * The caller owns the returned object.
 */
SelfTestCase *createOpenLibraryLimitsSelfTest();

/**
 * "Open Library apply" (no network): in a scratch data root it imports a generated EPUB,
 * maps a canned edition record and checks that only the chosen fields are stored, through the
 * edit rules, that a locked field is never pre-selected but changes when chosen, that an invalid
 * chosen value is refused without a write, that an unchanged Save afterwards writes nothing, and
 * that a cover is stored with `cover_source` "openlibrary". The caller owns the returned object.
 */
SelfTestCase *createOpenLibraryApplySelfTest();

/**
 * "HTTPS (Open Library)" (needs the real network; device only): one small search request to
 * https://openlibrary.org, only when the user turned Open Library on in Settings (SKIPPED
 * otherwise, with no request). PASS when a JSON answer arrives over TLS; FAIL with the TLS or
 * network error text otherwise. Reports whether Qt has SSL support. The caller owns the object.
 */
SelfTestCase *createHttpsSelfTest();

#endif

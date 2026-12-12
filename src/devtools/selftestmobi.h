#ifndef BERRYREADER_DEVTOOLS_SELFTESTMOBI_H
#define BERRYREADER_DEVTOOLS_SELFTESTMOBI_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "libmobi" self-test: checks that the libmobi shared library is loaded, that the
 * version it reports (mobi_version()) is the pinned release the app was built against, and that
 * mobi_init()/mobi_free() work; it reports the file the library was loaded from (expected:
 * app/native/lib/libmobi.so). No book is parsed here (see the "mobi" self-test). The caller
 * owns the returned object.
 */
SelfTestCase *createMobiSelfTest();

#endif

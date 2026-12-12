#ifndef BERRYREADER_DEVTOOLS_SELFTESTZIP_H
#define BERRYREADER_DEVTOOLS_SELFTESTZIP_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "zip" self-test: writes generated fixtures (core/zipfixture) into a scratch
 * data root and runs BookExtractor on them on the self-test worker thread, never the real
 * library. Checks that EPUB 2, EPUB 3 and font-obfuscated samples extract with the right
 * files, that zip-slip, absolute paths, a zip bomb, a huge entry, a lying header and a DRM
 * EPUB are refused, and that a failure mid-way or a cancel leaves no output folder. The
 * EPUB 3 extraction runs inside a `PerfTimer` ("import.extract"). The caller owns the
 * returned object.
 */
SelfTestCase *createZipSelfTest();

#endif

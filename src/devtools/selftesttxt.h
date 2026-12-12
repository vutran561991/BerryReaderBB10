#ifndef BERRYREADER_DEVTOOLS_SELFTESTTXT_H
#define BERRYREADER_DEVTOOLS_SELFTESTTXT_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "txt" self-test: in a scratch data root it registers generated text
 * files in place and lets the queue build them (FixtureImporter), and checks that UTF-8 with a byte
 * order mark, UTF-16 little endian and a Windows-1252 file end READY with a BBIF generation and load
 * in the reading session, that a 10 MB file gets chapters of about 50 KB, and that a binary file
 * and a file without text end FAILED with a stable reason ("invalid_book", "no_content") with the
 * file left in place. The caller owns the returned object.
 */
SelfTestCase *createTxtSelfTest();

#endif

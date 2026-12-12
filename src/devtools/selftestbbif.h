#ifndef BERRYREADER_DEVTOOLS_SELFTESTBBIF_H
#define BERRYREADER_DEVTOOLS_SELFTESTBBIF_H

class SelfTestCase;

/**
 * Debug-only self-test: checks SQLite v1->v2 upgrade & WAL/busy_timeout,
 * EPUB/MOBI6/TXT -> BBIF conversion, TOC fragment resolution, anchor remapping, CRC corruption
 * recovery, cancel cleanup, and original/data preservation in a scratch directory.
 */
SelfTestCase *createBbifSelfTest();

#endif

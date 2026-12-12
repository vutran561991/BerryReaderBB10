#ifndef BERRYREADER_DEVTOOLS_SELFTESTNATIVEREADER_H
#define BERRYREADER_DEVTOOLS_SELFTESTNATIVEREADER_H

class SelfTestCase;

/** Debug-only self-test verifying native layout, dual anchors, TOC/bookmark jumps. */
SelfTestCase *createNativeReaderSelfTest();

#endif

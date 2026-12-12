#ifndef BERRYREADER_DEVTOOLS_SELFTESTEPUB_H
#define BERRYREADER_DEVTOOLS_SELFTESTEPUB_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "epub" self-test: parses ten generated EPUBs (devtools/epubsamples) with
 * EpubParser in a scratch data root and checks metadata, reading order, table of contents
 * and cover files (including that cover.jpg and thumb.jpg stay within
 * their size limits), that DRM, zip-slip, a non-ZIP file, a hostile entity-declaring OPF
 * and a cancel are refused with nothing left in tmp/ or covers/, and, through the
 * registrar and queue (FixtureImporter) with a scratch database, that an EPUB ends READY
 * with its chapters, table of contents and cover stored, that a DRM EPUB ends FAILED with
 * the reason code and its file stays in place, and that a cancel while registering adds no
 * book. The caller owns the
 * returned object.
 */
SelfTestCase *createEpubSelfTest();

#endif

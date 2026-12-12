#ifndef BERRYREADER_DEVTOOLS_SELFTESTMOBIPARSE_H
#define BERRYREADER_DEVTOOLS_SELFTESTMOBIPARSE_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "mobi" self-test: in a scratch data root it registers generated books
 * in place and lets the queue build them (FixtureImporter, MobiParser, libmobi): a MOBI 6 book, a KF8
 * (.azw3) book and a PalmDOC (.prc) book must end READY with their EXTH metadata, cover and chapters;
 * a DRM book, a non-book Palm database, a truncated file and a file with a huge record count must end
 * FAILED with their stable reason ("drm", "invalid_book") with the file left in place; a `.pdb` file
 * is not importable; a broken EXTH header still gives a READY book; a details reset keeps the book
 * READY and a cancel while registering adds no book. The books are synthetic (core/mobifixture), not
 * real third-party files. The caller owns the returned object.
 */
SelfTestCase *createMobiParseSelfTest();

#endif

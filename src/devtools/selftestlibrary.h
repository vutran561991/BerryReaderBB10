#ifndef BERRYREADER_DEVTOOLS_SELFTESTLIBRARY_H
#define BERRYREADER_DEVTOOLS_SELFTESTLIBRARY_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "library" self-test: in a scratch data root it stores books in every state and
 * checks LibraryRepository (the three sort orders, search with literal `%`, `_` and a quote,
 * the reading percentage, a FAILED reason code, 200 books listed in one query) and the book
 * removal of LibraryWorker (row, chapters, reading position, `library/<id>/` and `covers/<id>/`
 * gone; another book, an unknown id and an invalid id untouched or refused). The model, the
 * ListView, the thumbnails and the worker thread are not part of it: they need the device.
 * The caller owns the returned object.
 */
SelfTestCase *createLibrarySelfTest();

#endif

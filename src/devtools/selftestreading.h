#ifndef BERRYREADER_DEVTOOLS_SELFTESTREADING_H
#define BERRYREADER_DEVTOOLS_SELFTESTREADING_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "reading" self-test: in a scratch data root it registers a generated
 * three chapter EPUB, lets the queue build it (FixtureImporter) and checks ReadingRepository (chapter
 * list and title, the saved reading position is restored and replaced, one row per book, the
 * saved chapter is found by its href, an unknown or not ready book is refused, the position
 * goes with the book, "continue reading" finds the READY book). The page, the renderer and the
 * worker thread are not part of it: they need the device. The caller
 * owns the returned object.
 */
SelfTestCase *createReadingSelfTest();

#endif

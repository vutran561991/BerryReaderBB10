#ifndef BERRYREADER_DEVTOOLS_SELFTESTBOOKMARKS_H
#define BERRYREADER_DEVTOOLS_SELFTESTBOOKMARKS_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "bookmarks" self-test: in a scratch database it stores bookmarks of a generated
 * book through BookmarkRepository and checks the reading order (chapter, then offset), the
 * chapter found by href (and the stored index when the href is gone), the stored anchor
 * and font_config_key, the duplicate rule (core::decideBookmarkAdd), removal (only of the
 * book's own row), the refusal of an unknown book and the cascade when the book is deleted.
 * Jumping to a bookmark after a font change needs the device. The
 * caller owns the returned object.
 */
SelfTestCase *createBookmarksSelfTest();

#endif

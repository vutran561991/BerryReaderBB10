#ifndef BERRYREADER_DEVTOOLS_SELFTESTFONTS_H
#define BERRYREADER_DEVTOOLS_SELFTESTFONTS_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "fonts" self-test: every packaged built-in font file (Literata, Noto Serif,
 * Noto Sans; four faces each) is read from the app's assets and must pass core::checkFontFile
 * with full Vietnamese coverage. Then, in a scratch data root, a custom font is imported
 * through FontWorker (a copy of Literata Regular), listed as usable with Vietnamese, stored
 * byte for byte in fonts/<id>/; a truncated file, a file with a wrong header, a .woff name and a
 * file over the size cap are refused and leave nothing behind; a damaged stored file is listed
 * as unusable and falls back to Literata; removal deletes the row and the folder. The caller
 * owns the returned object.
 */
SelfTestCase *createFontsSelfTest();

/**
 * The "font-rendering" self-test: MANUAL. The tester previews each font from the Fonts
 * page (the Vietnamese sample chapter in that font) and takes a screenshot; it never passes by
 * itself. The caller owns the returned object.
 */
SelfTestCase *createFontRenderingSelfTest();

#endif

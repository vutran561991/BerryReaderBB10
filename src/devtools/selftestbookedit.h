#ifndef BERRYREADER_DEVTOOLS_SELFTESTBOOKEDIT_H
#define BERRYREADER_DEVTOOLS_SELFTESTBOOKEDIT_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "book edit" self-test: in a scratch data root it imports a generated EPUB and checks
 * BookEditWorker (details read; a saved field is cleaned, stored and locked; an unchanged save
 * writes nothing; an empty title, a bad ISBN and a bad language are refused; a book that is
 * PROCESSING and an unknown id are refused; a chosen cover image is scaled to cover.jpg (at most
 * 1024 px) and thumb.jpg (at most 200 x 300), sets `cover_source` "user" and leaves no staging
 * folder; a text file, an empty file and a BMP are refused and the old cover is untouched) and
 * that a rebuild keeps the edited fields and the user cover while the "reset" rebuild restores the
 * parsed title and author, clears the locks and brings the embedded cover back. The edit page, the
 * file picker, the worker thread and the thumbnail shown after a change need the device.
 * The caller owns the returned object.
 */
SelfTestCase *createBookEditSelfTest();

#endif

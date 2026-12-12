#ifndef BERRYREADER_DEVTOOLS_SELFTESTLIBRARYSCAN_H
#define BERRYREADER_DEVTOOLS_SELFTESTLIBRARYSCAN_H

// Debug builds only (BR_DEVTOOLS). Device self-tests of the library folders and untrusted BBIF content.

#include <QtCore/QList>
#include <QtCore/QString>

class SelfTestCase;

/**
 * The library scan self-test ("library-scan"). In a scratch tree (a stand-in "device" and "SD" root)
 * it adds two library folders, scans them and checks: only the chosen folder plus ONE level of
 * subfolders is read, other extensions, hidden entries, symlinks and deeper levels are skipped,
 * every new book is QUEUED with exactly one job row and no byte is copied (no `original/`, no
 * `content/`, empty `tmp/`), a DRM book is kept as a FAILED row, an identical file in a second
 * folder becomes a second source of one book (the internal copy is active, the SD copy the
 * fallback and takes over when it vanishes), a rescan with nothing changed hashes nothing (time
 * logged for the S9 comparison), "Choose book" adds one file in place without adding its folder, a
 * renamed file relinks its book, a replaced file registers new content, a vanished file or folder
 * deletes nothing, and removing a folder removes only the books that live only there.
 *
 * When the SD card is present a second part adds a folder on the card, scans it and logs the
 * volume kind and the rescan time. PASS or FAIL come from the invariants the test checks itself;
 * the device result stays pending until a person has read a log from the Passport.
 */
SelfTestCase *createLibraryScanSelfTest();

/** The library self-tests ("library-scan" and "bbif-untrusted", see selftestbbifaudit.h), for the registry. The caller owns the returned objects. */
QList<SelfTestCase *> createLibrarySelfTests();

#endif

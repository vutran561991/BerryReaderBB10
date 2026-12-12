#ifndef BERRYREADER_DEVTOOLS_SELFTESTNATIVEREADEROPEN_H
#define BERRYREADER_DEVTOOLS_SELFTESTNATIVEREADEROPEN_H

// Debug builds only (BR_DEVTOOLS). Open-path regression cases of the "native reader" self-test.

#include <QtCore/QString>
#include <QtCore/QStringList>

class StoragePaths;

/**
 * Builds in memory three EPUBs and opens chapter 0 of each through NativeReaderEngine (the path of
 * a real open, after the same import and BBIF preparation as a real book):
 *  1. an SVG-only cover page followed by a text chapter: must open on chapter 1 with a page drawn;
 *  2. an empty first chapter followed by a text chapter: must open on chapter 1 with a page drawn;
 *  3. only chapters without content: must not draw a page and must fail with the reason
 *     "no readable chapter" (and must not crash).
 * The cases stop at the first failure. A failed open also leaves "[native] open fail code=<n> ..."
 * in the log.
 *
 * @param paths      storage root of the self-test (its database must already be open on `connection`)
 * @param connection name of the open SQLite connection
 * @param notes      receives measured facts (numbers and fixed words only)
 * @return an empty string when every case behaved as expected, otherwise the reason
 */
QString checkEmptyChapterOpens(const StoragePaths &paths, const QString &connection,
                               QStringList *notes);

#endif

#ifndef BERRYREADER_DEVTOOLS_SELFTESTCASES_H
#define BERRYREADER_DEVTOOLS_SELFTESTCASES_H

// Debug builds only (BR_DEVTOOLS).

#include <QtCore/QList>
#include <QtCore/QString>

class PerfProbe;
class SelfTestCase;

/** Reference text with stacked Vietnamese diacritics, d-stroke and o/u-horn letters. */
QString vietnameseReferenceText();

/**
 * Creates the built-in tests: storage, SQLite, database, import, fonts, Vietnamese rendering
 * (and per font), key
 * capture, volume keys, the loaded libmobi library, and the Open Library limits against a local fake server, the
 * Open Library apply path, and HTTPS to openlibrary.org (real network; skipped while the
 * Open Library setting is off).
 * The caller owns the returned objects.
 *
 * @param sharedFolder the log/export folder reported by DebugLog (may be empty)
 * @param perfProbe    receives the latencies of the stress test for the export (may be null)
 */
QList<SelfTestCase *> createBuiltInSelfTests(const QString &sharedFolder, PerfProbe *perfProbe = 0);

#endif

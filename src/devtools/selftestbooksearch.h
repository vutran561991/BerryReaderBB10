#ifndef BERRYREADER_DEVTOOLS_SELFTESTBOOKSEARCH_H
#define BERRYREADER_DEVTOOLS_SELFTESTBOOKSEARCH_H

// Debug builds only (BR_DEVTOOLS). Part of the "bbif" self-test.

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>

#include "platform/storagepaths.h"

class BbifPreparationService;
class FixtureImporter;

/** Counts the signals of a BookSearch for the restart stress case (not a production class). */
class BookSearchRecorder : public QObject
{
    Q_OBJECT

public:
    BookSearchRecorder() { reset(); }
    /** Zeroes every counter. */
    void reset() { results = 0; finishedDone = 0; finishedCancelled = 0; failedCount = 0; runningFlips = 0; }

    int results;            ///< Results delivered through resultsAdded.
    int finishedDone;       ///< finished() with cancelled == false.
    int finishedCancelled;  ///< finished() with cancelled == true.
    int failedCount;        ///< failed().
    int runningFlips;       ///< runningChanged().

public Q_SLOTS:
    void onResults(const QVariantList &batch) { results += batch.size(); }
    void onFinished(int, bool, bool cancelled) { if (cancelled) { ++finishedCancelled; } else { ++finishedDone; } }
    void onFailed(const QString &) { ++failedCount; }
    void onRunning() { ++runningFlips; }
};

/**
 * Imports and prepares a two-chapter EPUB written for this test and runs the book search worker
 * code (runBookSearch) on it: "cafe" matches cafe, CAF-E-ACUTE and the decomposed form and stops
 * at the 100-result cap with truncated set, a diacritic-free query finds a Vietnamese word and
 * the result anchors the right block and offset, an absent word finds nothing, a cancel returns
 * within a bounded time, and a missing generation fails cleanly. A last stress case drives a
 * BookSearch through many restarts, cancels and a refused query: the worker count
 * stays 1 and no event of an older run is accepted (only the newest query's single result and one
 * finished() arrive).
 * @return an empty string when everything matches, otherwise what did not
 */
QString checkBookSearch(const StoragePaths &paths, FixtureImporter &job, BbifPreparationService &prep);

#endif

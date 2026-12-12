#ifndef BERRYREADER_PLATFORM_BOOKSEARCHJOB_H
#define BERRYREADER_PLATFORM_BOOKSEARCHJOB_H

#include <QtCore/QString>
#include <QtCore/QVariantList>

#include "core/textsearch.h"
#include "storagepaths.h"

/** Receives the output of runBookSearch() and tells it when to stop (see BookSearchWorker). */
class IBookSearchSink
{
public:
    virtual ~IBookSearchSink() {}
    /** Asked before every block: true stops the search (a cancel, a new query, the book closed). */
    virtual bool shouldStop() const = 0;
    /** A batch of results (see runBookSearch for the keys). Called on the searching thread. */
    virtual void onResults(const QVariantList &batch) = 0;
};

/** How runBookSearch() ended. */
struct BookSearchSummary {
    BookSearchSummary() : ok(false), count(0), truncated(false), cancelled(false), elapsedMs(0) {}

    bool ok;          ///< false: the book could not be opened (see `error`).
    int count;        ///< Results delivered, at most berryreader::core::kMaxSearchResults.
    bool truncated;   ///< More matches exist than the cap.
    bool cancelled;   ///< Stopped by IBookSearchSink::shouldStop().
    QString error;    ///< Technical reason when !ok (never book text).
    int elapsedMs;
};

/**
 * Searches a whole book, blocking, on the calling thread (BookSearchWorker runs it on its own
 * QThread; never call it on the UI thread). Opens its own read-only BbifStore of the generation,
 * streams the blocks of every chapter in reading order (never a chapter whole), folds each block
 * (core::foldText) and collects at most core::kMaxSearchResults results. No timers. Stops at the
 * end of the book, at the cap, or at the next block after `sink->shouldStop()` turns true.
 *
 * Result map keys: spineIndex (int), chapterTitle (manifest title, may be empty), blockId and
 * codepointOffset (qulonglong; the offset is inside the block: a BbifAnchor target),
 * snippetHtml (escaped text with only our `<b>` around the match) and bookPermille (0..1000,
 * core::BookProgress). Results go out in batches of ten or at the end of a chapter.
 *
 * @param query a query already validated by core::normaliseQuery
 */
BookSearchSummary runBookSearch(const StoragePaths &paths, const QString &bookId,
                                const QString &generation,
                                const berryreader::core::FoldedText &query, IBookSearchSink *sink);

#endif

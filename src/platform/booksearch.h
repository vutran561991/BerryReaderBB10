#ifndef BERRYREADER_PLATFORM_BOOKSEARCH_H
#define BERRYREADER_PLATFORM_BOOKSEARCH_H

#include <QtCore/QAtomicInt>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantList>
#include <QtCore/QWaitCondition>

#include "booksearchjob.h"
#include "core/searchrun.h"
#include "core/textsearch.h"
#include "storagepaths.h"

class ReadingSession;

/**
 * The one reusable worker thread of the in-book search. It has no timers
 * and no event loop: run() sleeps on a condition until BookSearch hands it a job, calls
 * runBookSearch(), reports the end and sleeps again, until shutdown(). Created lazily by the first
 * valid search; there is never more than one, and it is never terminated.
 */
class BookSearchWorker : public QThread, public IBookSearchSink
{
    Q_OBJECT

public:
    explicit BookSearchWorker(const StoragePaths &paths, QObject *parent = 0);

    /**
     * Gives the idle worker a job and wakes it. UI thread only; BookSearch calls it only when the
     * worker is idle (core::SearchRun::takePending), so a job is never overwritten.
     * @param run   id of the search; every signal carries it so BookSearch drops stale ones
     * @param query validated, folded query
     */
    void submit(int run, const QString &bookId, const QString &generation,
                const berryreader::core::FoldedText &query);

    /**
     * Tells the worker which run is the newest. A job whose run differs stops at its next block.
     * Never blocks; safe from any thread (an atomic).
     */
    void setLatestRun(int run);

    /** Ends the thread after the job in progress stops (it is told to stop). Never blocks. */
    void shutdown();

    // IBookSearchSink
    bool shouldStop() const;
    void onResults(const QVariantList &batch);

Q_SIGNALS:
    void resultsReady(int run, const QVariantList &results);
    void searchEnded(int run, int count, bool truncated, bool cancelled, bool ok);

protected:
    void run();

private:
    StoragePaths m_paths;
    QAtomicInt m_latest;  ///< Newest run id (the UI thread writes, the worker reads per block).
    QMutex m_mutex;       ///< Guards the job slot, m_hasJob and m_quit.
    QWaitCondition m_wake;
    bool m_hasJob;
    bool m_quit;
    int m_jobRun;         ///< Run of the job in progress (written under m_mutex, read by the worker).
    QString m_jobBook;
    QString m_jobGeneration;
    berryreader::core::FoldedText m_jobQuery;
};

/**
 * Search in book (QML context object `bookSearch`, UI thread facade).
 * Whole book, case- and diacritic-insensitive (core::textsearch), at least 2 characters, at most
 * 100 results. One search at a time: a new start(), cancel(), or the reading session becoming
 * inactive stops the running one (cooperatively: the worker checks the newest run id before every
 * block). None of them waits for the worker: they bump the run (core::SearchRun), return at once
 * and answers of an older run are dropped. There is one reusable worker and one pending request;
 * a start() while the worker is still stopping the previous run waits in the pending slot, and the
 * newest request replaces an older one.
 *
 * QML: `start(query)`, `cancel()`, the property `running`, and the signals `resultsAdded(list)`
 * (maps with spineIndex, chapterTitle, blockId, codepointOffset, snippetHtml, bookPermille),
 * `finished(count, truncated, cancelled)` and `failed(reason)`. A result opens through
 * `readingSession.goToBbifLocation(spineIndex, blockId, codepointOffset)`.
 *
 * `failed` reasons (untranslated codes, the page translates them): "noBook", "tooShort",
 * "tooLong", "invalid" (the query is refused and the previous run is invalidated: its results
 * never appear and `running` is false) and "searchFailed" (the book could not be read). Only
 * counts and milliseconds are logged, never the query or the book text.
 */
class BookSearch : public QObject
{
    Q_OBJECT
    /** True from an accepted start() until finished() or failed(); false after a refused query. */
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)

public:
    /**
     * @param session     the reading session whose open book is searched (not owned)
     * @param storageRoot app data directory
     */
    BookSearch(ReadingSession *session, const QString &storageRoot, QObject *parent = 0);
    /**
     * Stops the worker and joins it once, bounded. This is the only wait in this class; it runs at
     * app exit and never on an interactive path.
     */
    ~BookSearch();

    bool running() const { return m_running; }

    /**
     * Starts searching the open book for `query`. The previous run is invalidated first (no
     * finished() for it); a refused query emits failed() and invalidates it too. Never waits for
     * the worker.
     */
    Q_INVOKABLE void start(const QString &query);

    /**
     * Stops the running search; finished(count so far, false, true) follows at once. No-op when
     * idle. Never waits for the worker.
     */
    Q_INVOKABLE void cancel();

#ifdef BR_DEVTOOLS
    /** Self-test seam: starts a search without a ReadingSession (the query is already folded). */
    void startForTest(const QString &bookId, const QString &generation,
                      const berryreader::core::FoldedText &query);
    /** Self-test: worker threads created so far (must stay 0 or 1). */
    int workerCount() const { return m_workerCreated; }
    /** Self-test: true while the worker still holds a job. */
    bool workerBusy() const { return m_state.workerBusy(); }
#endif

Q_SIGNALS:
    void runningChanged();
    void resultsAdded(const QVariantList &results);
    void finished(int count, bool truncated, bool cancelled);
    void failed(const QString &reason);

private Q_SLOTS:
    void onResults(int run, const QVariantList &results);
    void onEnded(int run, int count, bool truncated, bool cancelled, bool ok);
    void onSessionActiveChanged();

private:
    Q_DISABLE_COPY(BookSearch)

    /** Invalidates the current run (a refused query, a cancel) and tells the worker. */
    void invalidate();
    /** Stores a validated request as the pending one and hands it to the worker if it is idle. */
    void submit(const QString &bookId, const QString &generation,
                const berryreader::core::FoldedText &query);
    /** Hands the pending request to the worker when it is idle. */
    void pump();
    void setRunning(bool running);

    ReadingSession *m_session;
    StoragePaths m_paths;
    BookSearchWorker *m_worker;  ///< The one reusable worker (owned, created lazily).
    berryreader::core::SearchRun m_state;
    // The single pending request (the newest replaces an older one); valid while m_state.hasPending().
    QString m_pendingBook;
    QString m_pendingGeneration;
    berryreader::core::FoldedText m_pendingQuery;
    int m_count;       ///< Results received for the current search.
    bool m_running;
    int m_workerCreated;
};

#endif

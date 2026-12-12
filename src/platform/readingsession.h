#ifndef BERRYREADER_PLATFORM_READINGSESSION_H
#define BERRYREADER_PLATFORM_READINGSESSION_H

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bookprogress.h"

class IReaderViewport;
class PerfProbe;
class ReadingWorker;

/**
 * The reading session of one book: it opens the book in the native reader,
 * moves to the neighbouring chapter when a page turn runs into the edge of one, saves the
 * reading position and restores it when the book is opened again.
 *
 * Saving: the position (the character anchor: chapter href, spine index, character offset, snippet
 * and content version, together with the BBIF anchor; never a page or a pixel) is written at most
 * kPositionSaveDelayMs after it last changed, and at once when the app goes to the
 * background, is put to sleep, quits, or the reader closes. A save is one small statement on
 * the worker thread.
 *
 * Threading: this object and the viewport live on the UI thread. Every
 * SQLite and file access runs on one worker QThread (ReadingWorker). close() drops the book
 * state and the save timer.
 *
 * On-open build: the first open of a book builds its BBIF on
 * the worker. close() does not stop that build, so it finishes and the next open is instant (the
 * single worker serialises opens, so a second open of the same book waits and then finds the
 * generation). Only the destructor cancels it, so app exit does not wait for the whole build.
 *
 * QML: `readingSession.openBook(id)`, `findLastBook()` and `close()`, the properties
 * `active`, `title`, `chapterIndex`, `chapterCount` and `preparing`, and the signals `failed` and
 * `lastBookFound`. Chapter steps: the slot `stepChapter()`. Table of contents: `requestToc()`, `goToTocEntry()`. Bookmarks (
 * readingsessionbookmarks.cpp): `addBookmark()`, `requestBookmarks()`, `goToBookmark(id)`,
 * `removeBookmark(id)` and the signals `bookmarksLoaded` and `bookmarkAdded`.
 */
class ReadingSession : public QObject
{
    Q_OBJECT
    /** True from the moment a book is open (its first chapter is being shown) until close(). */
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    /** Title of the open book; empty when no book is open. */
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    /** Chapter on screen, 0-based; -1 when no book is open. */
    Q_PROPERTY(int chapterIndex READ chapterIndex NOTIFY chapterChanged)
    /** Number of chapters of the open book; 0 when no book is open. */
    Q_PROPERTY(int chapterCount READ chapterCount NOTIFY chapterChanged)
    /**
     * True from openBook() until the first page is shown or the open fails: the book may be
     * being built (the first open of a book has no BBIF yet) or laid out. The reader page shows
     * "Preparing the book...".
     */
    Q_PROPERTY(bool preparing READ preparing NOTIFY preparingChanged)
    /**
     * Whole-book position of the page on screen, 0..1000 (core::BookProgress); -1 when no book
     * is open or its text total is not known. The one number behind the footer, Go to,
     * Contents and Bookmarks (never the chapter percent).
     */
    Q_PROPERTY(int bookPermille READ bookPermille NOTIFY bookPermilleChanged)
    /** True when returnToPrevious() has a place to go back to (in-session memory only). */
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY hasPreviousChanged)

public:
    /**
     * @param storageRoot app data directory (StoragePaths::defaultRoot() in the app)
     * @param viewport    the reader viewport facade (not owned)
     * @param perfProbe   receives the open timing (may be null)
     */
    ReadingSession(const QString &storageRoot, IReaderViewport *viewport, PerfProbe *perfProbe,
                   QObject *parent = 0);
    /** Stops the worker thread after it has written every queued position. */
    ~ReadingSession();

    bool active() const;
    QString title() const;
    int chapterIndex() const;
    int chapterCount() const;
    bool preparing() const;
    int bookPermille() const { return m_bookPermille; }
    bool hasPrevious() const { return m_hasPrevious; }
    /** Book id of the open book (empty when none); read by the search worker. */
    QString bookId() const { return m_bookId; }
    /** Active BBIF generation of the open book (empty when none); read by the search worker. */
    QString generation() const { return m_generation; }
    /** Title of chapter `spineIndex` from the manifest (may be empty). */
    QString chapterTitleAt(int spineIndex) const;
    /** Whole-book progress arithmetic of the open book (UI thread only). */
    const berryreader::core::BookProgress &bookProgress() const { return m_progress; }

    /**
     * Opens a book at its saved position (the first chapter when it was never read). Asynchronous:
     * a book that is already open is saved and closed first, `active` turns true when the
     * book was found, and `failed` is emitted when it cannot be opened (not READY, no content/,
     * unreadable chapter).
     */
    Q_INVOKABLE void openBook(const QString &bookId);

    /** Asks for the book "Continue reading" opens; answered by lastBookFound(). */
    Q_INVOKABLE void findLastBook();

    /**
     * Saves the position, then forgets the book and stops the save timer. Safe to call when
     * nothing is open. Late answers of the worker for the closed book are ignored.
     */
    Q_INVOKABLE void close();

    /** Asks for the table of contents of the open book; answered by tocLoaded(). */
    Q_INVOKABLE void requestToc();

    /**
     * Opens a table-of-contents entry: chapter `spineIndex`, at the element `fragment` (an id,
     * may be empty for the chapter's top). The position becomes the usual character anchor
     * of what is shown and is saved like any other move.
     */
    Q_INVOKABLE void goToTocEntry(int spineIndex, const QString &fragment);

    /**
     * Bookmarks the position on screen: the character anchor the position save would write,
     * with the font_config_key of the current layout. Answered by bookmarkAdded(); the list
     * follows as bookmarksLoaded().
     */
    Q_INVOKABLE void addBookmark();

    /** Asks for the bookmarks of the open book (reading order); answered by bookmarksLoaded(). */
    Q_INVOKABLE void requestBookmarks();

    /**
     * Opens a bookmark of the last list sent by bookmarksLoaded(): its chapter (found by href,
     * core::resolveChapterIndex) at its character offset. The offset is used only on the text
     * it was measured on (same content version); otherwise the chapter opens at its top. The
     * position becomes the reading position and is saved like any other move.
     */
    Q_INVOKABLE void goToBookmark(int bookmarkId);

    /** Removes a bookmark of the open book; the new list follows as bookmarksLoaded(). */
    Q_INVOKABLE void removeBookmark(int bookmarkId);

    /**
     * Go to location, drag step (readingsessionprogress.cpp): pure arithmetic, no I/O. Returns
     * `known`, `permille` (clamped), `percent` (whole percent), `spineIndex`, `chapterCount` and
     * `chapterTitle` (may be empty: the UI shows "Chapter n"). `known` is false without an open
     * book or when the text total is unknown.
     */
    Q_INVOKABLE QVariantMap bookTargetPreview(int permille) const;

    /**
     * Go to location, the one Go: moves to whole-book position `permille`. The block is found on
     * the worker; the move is goToBbifAnchor. The place left is remembered for returnToPrevious().
     */
    Q_INVOKABLE void goToBookPermille(int permille);

    /**
     * Moves to a BBIF place (chapter, block, offset inside the block), e.g. a search result, with
     * the same path as goToBookmark(). The place left is remembered for returnToPrevious().
     */
    Q_INVOKABLE void goToBbifLocation(int spineIndex, qulonglong blockId, qulonglong codepointOffset);

    /** Moves back to the place before the last Go or search jump; one step, then hasPrevious is false. */
    Q_INVOKABLE void returnToPrevious();

public Q_SLOTS:
    /**
     * Opens the previous (direction < 0) or next chapter at its top (an input mapped to
     * "previous/next chapter"). Ignored without an open book, at the first or last chapter, and
     * while another chapter is being read (one change at a time, like a page turn at an edge).
     */
    void stepChapter(int direction);

Q_SIGNALS:
    void activeChanged();
    void titleChanged();
    void chapterChanged();
    void preparingChanged();
    void bookPermilleChanged();
    void hasPreviousChanged();
    /**
     * A book or chapter could not be opened. `reason` is translated, for the user;
     * `canRebuild` is false when rebuilding the content would give the same result (a chapter
     * that cannot be laid out, a book without readable text), so no "Rebuild content" is offered.
     * `filesMissing` is true when neither the built content nor the original file of the book
     * exists (the page offers "Check again", never a rebuild).
     */
    void failed(const QString &reason, bool canRebuild, bool filesMissing);
    /** Answer to findLastBook(); `bookId` is empty when no book is readable. */
    void lastBookFound(const QString &bookId);
    /** Answer to requestToc(): see ReadingWorker::tocLoaded for the entry keys, plus `bookPermille`
     *  (whole-book permille of the start of the entry's chapter, -1 unknown). */
    void tocLoaded(const QVariantList &entries);
    /** The bookmarks of the open book: see ReadingWorker::bookmarksLoaded for the entry keys, plus
     *  `bookPermille` (whole-book permille from core::BookProgress, -1 unknown). */
    void bookmarksLoaded(const QVariantList &entries);
    /**
     * Answer to addBookmark(): `added` is true when a bookmark was stored; `message` is the
     * translated text for the user (stored, already bookmarked, limit, no position yet, error).
     */
    void bookmarkAdded(bool added, const QString &message);
    /** Go to (goToBookPermille) could not move: `message` is translated, for a toast. */
    void goToFailed(const QString &message);
    /**
     * A page of the open book was committed (the viewport reported its position). The first one
     * after an open or a move is when the page is ready, so the Go to Sheet can re-read
     * bookTargetPreview() (its `ready` flag) without a timer.
     */
    void pageCommitted();

private Q_SLOTS:
    void onBookOpened(int token, const QVariantMap &info);
    void onTocLoaded(int token, const QVariantList &entries);
    void onBookmarksLoaded(int token, const QVariantList &entries);
    void onBookmarkAdded(int token, int result);
    void onMoved(int page, int pages, int permille, bool paged, const QString &edge);
    /** A link inside the book was tapped: opens its target like any other move. */
    void onLinkActivated(int chapterIndex, qulonglong blockId, qulonglong codepointOffset);
    void onSaveTimer();
    /** The viewport reports the whole-book position (bookMoved, same commit point as moved). */
    void onBookMoved(int bookPermille, int spineIndex);
    void onBookPositionLocated(int token, bool ok, int spineIndex, qulonglong blockId,
                               qulonglong offsetInBlock);
    void onAppPaused();
    /** Device low on memory (native engine): writes the reading position at once. */
    void onLowMemory();
    /** The viewport reported why the book could not be shown (reason: core::openFailReason). */
    void onNativeError(const QString &reason);

private:
    Q_DISABLE_COPY(ReadingSession)

    /** Translated text for a core::ReadingError (readingsessionopen.cpp). */
    static QString errorText(int error);
    /** Emits preparingChanged() when preparing() changed since the last call. */
    void updatePreparing();
    void reset();
    void markDirty();
    void flush();
    void goToNeighbour(int direction, bool atEnd);
    void connectLifecycle();
    void connectBookmarks();
    /** Keeps `place` as the target of returnToPrevious(). */
    void rememberPrevious(const berryreader::core::BbifAnchor &place);
    void setBookPermille(int permille);
    void clearPrevious();
    /** Moves to a BBIF place of the open book (shared by goToBbifLocation and Go). */
    bool moveToBbif(int spineIndex, unsigned long blockId, unsigned long offsetInBlock, bool remember);
    bool currentBookAnchor(berryreader::core::Anchor *anchor) const;
    /**
     * The engine skips a chapter without content (an SVG cover, a blank page), so the chapter on
     * screen can differ from `m_chapterIndex`. Takes the shown chapter over.
     * @return true when `m_chapterIndex` changed
     */
    bool syncChapterFromViewport();
    void goToAnchor(const berryreader::core::Anchor &target,
                    const berryreader::core::BbifAnchor *bbifTarget = 0);

    ReadingWorker *m_worker;
    QThread m_thread;
    IReaderViewport *m_viewport;
    QPointer<QObject> m_viewportObj;
    PerfProbe *m_perfProbe;

    int m_token;           ///< Changes on every open and close; older answers are ignored.
    bool m_opening;        ///< openBook() sent, bookOpened() not yet received.
    bool m_preparingShown; ///< The last preparing value QML was told about.
    bool m_firstFramePending; ///< The viewport was asked to open the book; its first frame is not in.
    bool m_active;
    QString m_bookId;
    QString m_generation;  ///< Active BBIF generation of the open book.
    QString m_title;
    QStringList m_hrefs;   ///< Chapter hrefs in spine order.
    QStringList m_chapterTitles;  ///< Manifest chapter titles in spine order (may hold empty ones).
    berryreader::core::BookProgress m_progress;  ///< Code points per chapter (UI thread).
    int m_bookPermille;    ///< Last whole-book position from the viewport; -1 unknown.
    bool m_hasPrevious;
    berryreader::core::BbifAnchor m_previousAnchor;  ///< Valid while m_hasPrevious; cleared on close.
    int m_chapterIndex;
    QVariantList m_bookmarks;  ///< Last list sent to QML (at most core::kMaxBookmarksPerBook).
    bool m_dirty;          ///< The position changed since it was last handed to the worker.

    QTimer m_saveTimer;    ///< The one persistent timer: the debounced position save.
    QElapsedTimer m_openClock;
};

#endif

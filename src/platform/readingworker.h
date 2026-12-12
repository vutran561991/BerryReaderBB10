#ifndef BERRYREADER_PLATFORM_READINGWORKER_H
#define BERRYREADER_PLATFORM_READINGWORKER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

#include "database.h"
#include "storagepaths.h"

/**
 * The part of the ReadingSession that lives on its worker QThread (threading rules):
 * every SQLite and file access of the reading session runs here, never on the
 * UI thread. It owns the "reading" database connection, opened on first use on this thread
 * and closed by shutdown(). Results go back through queued signals; it never touches
 * Cascades or QML objects.
 */
class ReadingWorker : public QObject
{
    Q_OBJECT

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit ReadingWorker(const QString &storageRoot);

public Q_SLOTS:
    /**
     * Loads a book: metadata, chapter list, stored position and the start chapter. It opens a READY
     * book with an available file and a valid active BBIF generation only and NEVER builds:
     * any other book is refused with core::readingErrorForRefusal, and a book
     * whose generation is missing or corrupt is put back in the build queue. Answers with bookOpened().
     */
    void openBook(int token, const QString &bookId);

    /**
     * Stores a reading position (legacy character anchor fields plus optional Schema v2 BBIF anchor
     * fields in `anchorData`) with the font_config_key of the layout it was read in.
     */
    void saveAnchor(const QString &bookId, const QVariantMap &anchorData);

    /** Reads the table of contents of a book. Answers with tocLoaded(). */
    void loadToc(int token, const QString &bookId);

    /** Finds the book "Continue reading" opens. Answers with lastBookFound(). */
    void findLastBook();

    /** Reads the bookmarks of a book. Answers with bookmarksLoaded(). */
    void loadBookmarks(int token, const QString &bookId);

    /**
     * Bookmarks a position (`anchorData` holds the character anchor + optional Schema v2 BBIF fields and
     * fontConfigKey) unless core::decideBookmarkAdd refuses it. Answers with bookmarkAdded(),
     * then bookmarksLoaded() with the new list.
     */
    void addBookmark(int token, const QString &bookId, const QVariantMap &anchorData);

    /** Removes one bookmark of a book. Answers with bookmarksLoaded() (the list after it). */
    void removeBookmark(int token, const QString &bookId, int bookmarkId);

    /**
     * Resolves a whole-book place to a block: chapter `spineIndex`, code point `chapterCodepoint`
     * counted from the chapter start (BbifStore::findBlockAtCodepoint through the reader). Opens
     * its own read-only BbifStore of `generation`; no database access. Answers with
     * bookPositionLocated().
     */
    void locateBookPosition(int token, const QString &bookId, const QString &generation,
                            int spineIndex, qulonglong chapterCodepoint);

    /** Closes the database connection on this thread. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    /**
     * Answer to openBook(). `info` keys: error (core::ReadingError, 0 = ok), title (string),
     * hrefs (string list, spine order), startIndex (int), generation (the BBIF generation to
     * open), chapterCodepoints (list of qulonglong, one per chapter, from the manifest),
     * chapterTitles (string list, same order, may hold empty strings) and hasBbifPosition
     * (bool) with, when set, bbifHref, bbifSpine, bbifBlockId,
     * bbifCpOffset, bbifSnippet and bbifHash.
     */
    void bookOpened(int token, const QVariantMap &info);
    /**
     * Answer to locateBookPosition(): the block and the offset inside it (a BBIF anchor target)
     * when `ok`; `spineIndex` is the asked chapter.
     */
    void bookPositionLocated(int token, bool ok, int spineIndex, qulonglong blockId,
                             qulonglong offsetInBlock);
    /** Answer to findLastBook(); empty when there is no readable book. */
    void lastBookFound(const QString &bookId);
    /**
     * Answer to loadToc(): one map per entry with `title` (empty: the UI shows "Chapter n"),
     * `level`, `spineIndex` and `fragment` (core::buildTocItems). Empty when it cannot be read.
     */
    void tocLoaded(int token, const QVariantList &entries);
    /**
     * Bookmarks of a book in reading order, one map per bookmark with `id`, `chapterHref`,
     * `spineIndex` (stored), `chapterIndex` (found by href), `chapterTitle` (may be empty: the
     * UI shows "Chapter n"), `offset`, `snippet` (raw), `preview` (core::bookmarkPreview),
     * `contentVersion`, `createdAt` (Unix seconds) and `chapterCodepoint` (offset of the place in
     * its chapter in code points, -1 when unknown). Empty when it cannot be read.
     */
    void bookmarksLoaded(int token, const QVariantList &entries);
    /** Answer to addBookmark(): `result` is a core::BookmarkAddResult. */
    void bookmarkAdded(int token, int result);

private:
    bool ensureDatabase(QString *error);
    QVariantList readBookmarks(const QString &bookId);

    StoragePaths m_paths;
    Database m_database;
};

#endif

#ifndef BERRYREADER_PLATFORM_BOOKMARKREPOSITORY_H
#define BERRYREADER_PLATFORM_BOOKMARKREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>

#include "core/anchor.h"
#include "core/bbifanchor.h"

/** One row of the `bookmarks` table (schema v2) with what the list shows about its chapter. */
struct StoredBookmark {
    StoredBookmark() : id(0), hasBbifAnchor(false), chapterIndex(0), createdAt(0) {}

    int id;                                 ///< bookmarks.id (AUTOINCREMENT).
    berryreader::core::Anchor anchor;       ///< The logical anchor, bounded by core::makeAnchor.
    bool hasBbifAnchor;                     ///< True when Schema v2 BBIF columns are populated.
    berryreader::core::BbifAnchor bbifAnchor;
    /** Spine index of the chapter found by the stored href (the stored index when not found). */
    int chapterIndex;
    QString chapterTitle;                   ///< chapters.title of that chapter; empty when unknown.
    qint64 createdAt;                       ///< Unix seconds (UTC).
};

/**
 * The bookmarks of a book in the `bookmarks` table of schema v1 (no schema
 * change): each one is a logical anchor (chapter href, spine index, character offset, snippet,
 * content version) plus the font_config_key of the layout it was made in, never a page or a
 * pixel. Uses the QtSql connection named at construction, which must belong to the calling
 * thread (see Database); every call is one statement. Only the reading worker thread calls it,
 * so no SQLite work happens on the UI thread. Rows go with their book (foreign key cascade).
 */
class BookmarkRepository
{
public:
    explicit BookmarkRepository(const QString &connectionName);

    /**
     * The bookmarks of a book in reading order (chapter, then offset, then age), at most
     * core::kMaxBookmarksPerBook rows.
     * @return false when the query failed (`error` gets the text, may be null)
     */
    bool list(const QString &bookId, QList<StoredBookmark> *bookmarks, QString *error) const;

    /**
     * Stores a bookmark. The overload taking `bbifAnchor` dual-writes Schema v2 BBIF columns.
     * @param id receives the new row id (may be null)
     * @return false when the book does not exist (foreign key) or the write failed
     */
    bool insert(const QString &bookId, const berryreader::core::Anchor &anchor,
                const QString &fontConfigKey, int *id, QString *error);
    bool insert(const QString &bookId, const berryreader::core::Anchor &anchor,
                const QString &fontConfigKey, int *id, QString *error,
                const berryreader::core::BbifAnchor *bbifAnchor);

    /**
     * Removes one bookmark of this book; an id of another book is not touched.
     * @return false when no row was removed or the statement failed
     */
    bool remove(const QString &bookId, int bookmarkId, QString *error);

private:
    QString m_connection;
};

#endif

#ifndef BERRYREADER_PLATFORM_LIBRARYREPOSITORY_H
#define BERRYREADER_PLATFORM_LIBRARYREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>

#include "core/librarypolicy.h"

/** One book as the library list shows it (a row of `books` plus the reading progress). */
struct LibraryItem {
    LibraryItem()
        : progress(-1)
        , lastOpenedAt(0)
        , addedAt(0)
    {
    }

    QString id;
    QString format;
    QString title;        ///< May be empty (a book that failed before its title was read).
    QString author;
    QString state;        ///< "QUEUED", "PROCESSING", "READY", "PAUSED" or "FAILED".
    QString stateError;   ///< Stable code (core::parseStateError); empty unless FAILED.
    int progress;         ///< Reading position in whole percent (approximate), -1 when none is stored.
    qint64 lastOpenedAt;  ///< Unix seconds, 0 = never opened.
    qint64 addedAt;
};

/**
 * Reads the book list of the library screen and removes a book row. Uses
 * the QtSql connection named at construction, which must belong to the calling thread (see
 * Database). It only reads the database: files (covers, folders) are the worker's business.
 */
class LibraryRepository
{
public:
    explicit LibraryRepository(const QString &connectionName);

    /**
     * Lists the books in the given order. Every row is returned, whatever its state.
     *
     * @param search text matched against title and author (already cleaned with
     *               core::normaliseSearch; matched literally); empty = no filter. SQLite's
     *               LIKE ignores case for ASCII letters only, so "đ" and "Đ" differ.
     * @param items  replaced by the result
     * @return false when the query failed (then `error` says why)
     */
    bool listBooks(berryreader::core::LibrarySort sort, const QString &search,
                   QList<LibraryItem> *items, QString *error) const;

    /**
     * Reads one book by ID with the same columns and the same reading percentage as listBooks(),
     * whatever the Library filter or sort (Book details).
     *
     * @param found false when no such book exists (the call itself still succeeds)
     * @return false when the query failed (then `error` says why)
     */
    bool findItem(const QString &bookId, bool *found, LibraryItem *item, QString *error) const;

    /**
     * Counts every book by stored state (all books, whatever the search or filter): the numbers
     * of "3 of 10 ready" and of the failures in the Library header.
     *
     * @return false when the query failed (then `error` says why)
     */
    bool countStates(berryreader::core::LibraryCounts *counts, QString *error) const;

    /**
     * Deletes the row of one book; chapters, toc, reading position and bookmarks go with it
     * (ON DELETE CASCADE). Files are not touched. Returns false when the book does not exist
     * or the statement failed.
     */
    bool deleteBookRow(const QString &bookId, QString *error);

private:
    QString m_connection;
};

#endif

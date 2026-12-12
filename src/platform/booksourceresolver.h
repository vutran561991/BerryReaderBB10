#ifndef BERRYREADER_PLATFORM_BOOKSOURCERESOLVER_H
#define BERRYREADER_PLATFORM_BOOKSOURCERESOLVER_H

#include <QtCore/QString>

#include "core/availability.h"
#include "storagepaths.h"

/** What BookSourceResolver::resolve found for one book. */
struct ResolvedSource {
    ResolvedSource()
        : availability(berryreader::core::kUnavailableMissing)
        , legacy(false)
        , sourceCount(0)
    {
    }

    /** The file to read, or empty when no copy is present (then `availability` says why). */
    QString path;
    berryreader::core::Availability availability;
    bool legacy;            ///< The old `library/<id>/original/` copy (no source row exists).
    int sourceCount;        ///< `book_sources` rows of the book.
    QString volumeKind;     ///< "internal" or "sd" of the chosen copy; empty for a legacy copy.

    bool available() const { return !path.isEmpty(); }
};

/**
 * The one place that answers "where is this book's file now?" (every former
 * `originalDirectory` caller goes through it). A book of a library folder has one `book_sources`
 * row per copy; the resolver checks each (regular file, not a symlink, readable, same size as the
 * scan registered) and picks the active one with core::chooseActiveSource: the copy on internal
 * storage, otherwise the SD copy. A book without source rows is a legacy copy-imported book: its
 * file is the one under `library/<id>/original/`.
 *
 * Availability is computed here on each call and never stored. A missing file never deletes
 * anything. Blocking file and SQLite work: never on the UI thread; the connection must belong to
 * the calling thread.
 */
class BookSourceResolver
{
public:
    BookSourceResolver(const StoragePaths &paths, const QString &connectionName);

    /** Resolves `bookId`; `error` (may be null) receives a database error, in which case the result is "missing". */
    ResolvedSource resolve(const QString &bookId, QString *error = 0) const;

    /**
     * The runtime check of one copy: present, a regular readable file (not a symlink), same size as
     * registered. The one rule behind resolve(), also used by the library list (LibraryAvailability).
     */
    static berryreader::core::Availability checkCopy(const QString &path, qint64 registeredSize);

    /** Shorthand for resolve(bookId).path. */
    QString filePath(const QString &bookId) const;

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

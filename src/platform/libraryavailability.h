#ifndef BERRYREADER_PLATFORM_LIBRARYAVAILABILITY_H
#define BERRYREADER_PLATFORM_LIBRARYAVAILABILITY_H

#include <QtCore/QHash>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "storagepaths.h"

/**
 * "Is this book's file there now?" for the whole library list (computed
 * at runtime, never stored). BookSourceResolver answers it for one book with two queries and a
 * `stat`; a list of thousands of books would repeat that thousands of times at every refresh, so
 * this class reads the source index once (folders and file sources, in bounded batches), `stat`s
 * each copy with BookSourceResolver::checkCopy and keeps the answer per book until invalidate().
 * A book without source rows is resolved on its own (the old copy under library/<id>/original).
 *
 * The answer is a cache of runtime observations, not a stored state: the owner calls invalidate()
 * when files may have changed (a scan finished, the app came back, the user pressed Refresh).
 * Blocking file and SQLite work: never on the UI thread; the connection belongs to the calling thread.
 */
class LibraryAvailability
{
public:
    LibraryAvailability(const StoragePaths &paths, const QString &connectionName);

    /** Forgets every answer: the next resolve() looks at the files again. */
    void invalidate();

    /**
     * Fills `available` with one entry per id in `bookIds`.
     *
     * @return false when the source index could not be read (`error` says why); then every book is
     *         reported as available, so a database fault never greys out the whole library
     */
    bool resolve(const QStringList &bookIds, QHash<QString, bool> *available, QString *error);

private:
    bool rebuild(QString *error);

    StoragePaths m_paths;
    QString m_connection;
    QHash<QString, bool> m_cache;
    bool m_fresh;
};

#endif

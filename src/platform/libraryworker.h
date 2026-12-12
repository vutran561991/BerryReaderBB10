#ifndef BERRYREADER_PLATFORM_LIBRARYWORKER_H
#define BERRYREADER_PLATFORM_LIBRARYWORKER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "core/deleteplan.h"
#include "database.h"
#include "libraryavailability.h"
#include "storagepaths.h"

/**
 * The part of the LibraryModel that lives on its worker QThread (threading
 * rules): every SQLite and file access of the library screen runs here, never on the UI thread.
 * It owns the "library" database connection, opened on first use on this thread and closed by
 * shutdown(). Results go back through queued signals; it never touches Cascades or QML objects.
 */
class LibraryWorker : public QObject
{
    Q_OBJECT

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit LibraryWorker(const QString &storageRoot);

    /**
     * Removes a book from the library with BookDeleter (flow `flow`, default: keep the user's
     * file): stops its running job, deletes the row first, then `library/<id>/`, `covers/<id>/`,
     * `BBIF/<id>/` and `BBIF/.staging/<id>/`. A folder that cannot be removed is logged and left
     * for the startup sweep. The book the reader has open is refused. Pure file/SQLite work for the
     * worker, also called directly by the self-test.
     *
     * @param refusedBecauseOpen optional: set to true when the delete was refused because the reader
     *        has the book open (the UI then asks the user to close it), false otherwise
     * @return true when the row is gone; false for an unknown book, the open book or a failure
     */
    static bool removeBook(const StoragePaths &paths, const QString &connectionName,
                           const QString &bookId, QString *error,
                           berryreader::core::DeleteFlow flow = berryreader::core::kDeleteKeepFile,
                           bool *refusedBecauseOpen = 0);

    /**
     * Whether the book can be read now. Read-only: it asks BookSourceResolver for a
     * present copy of the book file (a folder source, a file source or the legacy copy) and looks
     * at the manifest of the active generation under BBIF; it never opens, parses or builds.
     *
     * @param activeGeneration the book's `books.active_generation` (empty: none was built)
     * @return keys `sourcePresent` (also `originalPresent`, the name the UI still uses),
     *         `contentPresent` (bool), `available` (the book file is present), `legacy` (bool, the
     *         old copy under `library/<id>/original/`) and `volumeKind` (the chosen copy's volume;
     *         empty for a legacy copy or when no copy is present)
     */
    static QVariantMap checkFiles(const StoragePaths &paths, const QString &connectionName,
                                  const QString &bookId, const QString &activeGeneration);

    /**
     * Reads one book by ID, whatever the Library filter (Book details): the keys of a list
     * row (id, title, author, state, stateError, progress, cover, coverStamp, built with the same
     * query and the same percentage as load()) plus format (lower case), fileSize (bytes),
     * language and originalName (display only, never a path). Read-only. Pure SQLite/file work for
     * the worker, also called directly by the self-test.
     *
     * @param row   set only when the book was found
     * @param found false when no such book exists (the call itself still succeeds)
     * @return false when a query failed (then `error` says why)
     */
    static bool readDetails(const StoragePaths &paths, const QString &connectionName,
                            const QString &bookId, QVariantMap *row, bool *found, QString *error);

public Q_SLOTS:
    /**
     * Loads the list. With `readPreferences` the stored view and sort replace `sort` first
     * (the first load after start). Each book gets its availability (a runtime `stat`, cached until
     * invalidateAvailability()) and the filter is applied on its display state. Answers with
     * countsLoaded() (every book, whatever the search and filter) and then loaded().
     *
     * @param sort   core::LibrarySort name ("recent", "title", "added")
     * @param search text typed in the search field (cleaned here)
     * @param filter core::LibraryFilter name ("all", "ready", "processing", "unavailable")
     */
    void load(bool readPreferences, const QString &sort, const QString &search, const QString &filter);

    /** The files may have changed (scan finished, app back, Refresh): the next load looks at them again. */
    void invalidateAvailability();

    /** Reads the library folders and single files for the sources page. Answers with sourcesLoaded(). */
    void loadSources();

    /** Stores one preference (`library.view` or `library.sort`). Failures are logged. */
    void savePreference(const QString &key, const QString &value);

    /** Removes a book from the library, keeping the user's file (see removeBook). Answers with bookDeleted(). */
    void deleteBook(const QString &bookId);

    /** Removes the book and deletes its file in the user's folder. Answers with bookDeleted(). */
    void deleteBookWithFile(const QString &bookId);

    /** Removes a book whose file is gone, with everything derived. Answers with bookDeleted(). */
    void deleteMissingBook(const QString &bookId);

    /**
     * Reads the stored details of one book by ID (see readDetails; independent of the list and its
     * filter). Answers with detailsLoaded(), always with the same `bookId` and `requestId`.
     */
    void loadDetails(const QString &bookId, int requestId);

    /** Checks the files of one book (see checkFiles). Answers with availabilityChecked(). */
    void checkAvailability(const QString &bookId);

    /** Closes the database connection on this thread. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    /**
     * Answer to load(). On failure `ok` is false and `items` is empty. `view` and `sort` are the
     * values in use ("grid"/"list", "recent"/"title"/"added"). `items` holds one QVariantMap
     * per book: id, title, author, state, stateError, progress (int, -1 = none), cover (path of
     * thumb.jpg when the file exists, else empty), coverStamp (modification time of that file, 0 = none),
     * available (bool: the book file is there now; a book that is not stays in the list, greyed).
     */
    void loaded(bool ok, const QString &view, const QString &sort, const QVariantList &items);
    /** Books per stored state (all books): ready, queued, processing, paused, failed. Sent before loaded(). */
    void countsLoaded(int ready, int queued, int processing, int paused, int failed);
    /**
     * Answer to loadSources(): the maps of LibrarySourceListing (`folders`, `files`) and `moreFiles`.
     * On failure `ok` is false and the lists are empty.
     */
    void sourcesLoaded(bool ok, const QVariantList &folders, const QVariantList &files, int moreFiles);
    /** Answer to deleteBook(). */
    /** `bookOpen` is true when the delete was refused because the reader has the book open. */
    void bookDeleted(const QString &bookId, bool ok, bool bookOpen);
    /**
     * Answer to loadDetails(). `reply` always holds bookId, requestId (echoed) and removed (true
     * when the book does not exist any more, false for a database failure); when `ok` it also holds
     * `row`, the map of readDetails().
     */
    void detailsLoaded(const QString &bookId, int requestId, bool ok, const QVariantMap &reply);
    /**
     * Answer to checkAvailability(): the keys of checkFiles() plus `originalName` (display only)
     * and `known` (false when the book or the database could not be read: nothing is said
     * about the files then).
     */
    void availabilityChecked(const QString &bookId, const QVariantMap &result);

private:
    bool ensureDatabase(QString *error);

    StoragePaths m_paths;
    Database m_database;
    LibraryAvailability m_availability;
};

#endif

#ifndef BERRYREADER_PLATFORM_LIBRARYMODEL_H
#define BERRYREADER_PLATFORM_LIBRARYMODEL_H

#include <bb/cascades/DataModel>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

class LibraryWorker;

/**
 * The list of books of the library screen: a Cascades DataModel that lives on
 * the UI thread and holds only metadata (one small map per book, no cover image). The ListView
 * creates items for the visible rows only, and each item's ImageView loads its own thumbnail
 * file, so covers are loaded lazily and never all at once; the app keeps no cover cache.
 *
 * All SQLite and file work (the list query, the preferences, deleting a book) runs on one
 * worker QThread owned by this object (LibraryWorker, the same pattern as ReadingSession). At
 * most one list query is in flight; a request made meanwhile is remembered and run afterwards
 * with the latest search and sort, so typing in the search field never builds a queue.
 *
 * A new list is compared with the shown one: an unchanged order only updates the rows whose
 * data changed (`itemUpdated`), one removed book emits `itemRemoved`, anything else resets the
 * list (`itemsChanged`).
 *
 * Item types for the ListView: "grid" or "list", following the stored view choice. Each item's
 * data is a map with id, title (never empty), author, state (stored), display ("ready", "queued",
 * "processing", "paused", "failed" or "unavailable": core::libraryDisplayState, a missing book file
 * wins over every state), ready (bool: openable look), grey (bool: every display but ready),
 * spinner (bool: only the book being built), buildPercent (0..100 of the book being built, -1 when
 * unknown), statusText (translated, short), shortStatus (translated, for the grid caption: "NN%", "New", "Queued",
 * "Preparing", "Failed"...; the long failure reason stays in statusText and tapText), statusAlert (bool:
 * failed or not available), tap ("open", "message" or "askDelete"), tapText
 * (translated message for "message"), available (bool), canRebuild, canRetry (bool), cover (URL of
 * the thumbnail, empty when there is none) and progress (reading percent, -1 = none).
 *
 * The book being built is told by the queue through setActiveJob() (throttled by the queue): only
 * that one row is announced with `itemUpdated`; no list reload happens per progress step.
 *
 * QML context object `libraryModel`: `dataModel: libraryModel`, `refresh()`, `setSearch()`,
 * `setSort()`, `setFilter()`, `setGridView()`, the delete calls and the properties below.
 */
class LibraryModel : public bb::cascades::DataModel
{
    Q_OBJECT
    /** True for the grid view, false for the list view. Stored in preferences. */
    Q_PROPERTY(bool gridView READ gridView NOTIFY viewChanged)
    /** Default columns of the grid before the list is measured (use columnsForWidth() afterwards). */
    Q_PROPERTY(int columns READ columns CONSTANT)
    /** "recent", "title" or "added". Stored in preferences. */
    Q_PROPERTY(QString sort READ sort NOTIFY sortChanged)
    /** Books in the shown list (after the search filter). */
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /** True once the first answer arrived (a list or a failure). */
    Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)
    /** True when the last query failed; the old list stays shown. */
    Q_PROPERTY(bool loadFailed READ loadFailed NOTIFY stateChanged)
    /** True while the search field has text. */
    Q_PROPERTY(bool searching READ searching NOTIFY stateChanged)
    /** "all", "ready", "processing" (queued, processing, paused, failed) or "unavailable" (core::LibraryFilter). Not stored. */
    Q_PROPERTY(QString filter READ filter NOTIFY filterChanged)
    /** Books READY, in the whole library (not only in the shown list). */
    Q_PROPERTY(int readyCount READ readyCount NOTIFY countsChanged)
    /** All books of the library, whatever the search and filter. */
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countsChanged)
    /** Books queued, processing or paused. */
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY countsChanged)
    /** Books whose build failed. */
    Q_PROPERTY(int failedCount READ failedCount NOTIFY countsChanged)

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit LibraryModel(const QString &storageRoot, QObject *parent = 0);
    /** Stops the worker thread (waits for it). */
    ~LibraryModel();

    // bb::cascades::DataModel
    virtual int childCount(const QVariantList &indexPath);
    virtual bool hasChildren(const QVariantList &indexPath);
    virtual QString itemType(const QVariantList &indexPath);
    virtual QVariant data(const QVariantList &indexPath);

    bool gridView() const;
    int columns() const;
    QString sort() const;
    int count() const;
    bool loaded() const;
    bool loadFailed() const;
    bool searching() const;
    QString filter() const;
    int readyCount() const;
    int totalCount() const;
    int pendingCount() const;
    int failedCount() const;

    /** Reads the list again (after an import, a rebuild, reading or a change of the language). */
    Q_INVOKABLE void refresh();
    /** Grid columns for a measured list width in pixels (core::libraryGridColumns). */
    Q_INVOKABLE int columnsForWidth(int widthPx) const;
    /** Filters by title and author; empty text shows every book. */
    Q_INVOKABLE void setSearch(const QString &text);
    /** Chooses the order ("recent", "title", "added"; anything else = "recent") and stores it. */
    Q_INVOKABLE void setSort(const QString &name);
    /** Shows all books, only the ready ones, the not ready ones or the failed ones (not stored). */
    Q_INVOKABLE void setFilter(const QString &name);
    /**
     * Reads the list again and looks at the book files again (a scan finished, the app came back,
     * Refresh): books whose file is gone turn "not available", and back when it returns.
     */
    Q_INVOKABLE void recheckAvailability();
    /** Chooses the grid or the list view and stores it. */
    Q_INVOKABLE void setGridView(bool grid);
    /**
     * Removes a book from the library: its row, its folder and its cover (never the book file).
     * Runs on the worker; `deleteFinished` follows and the list is read again.
     */
    Q_INVOKABLE void deleteBook(const QString &bookId);
    /** Removes the book and deletes its file in the user's folder. The UI asks first. */
    Q_INVOKABLE void deleteBookWithFile(const QString &bookId);
    /** Removes a book whose file is gone, with everything derived. The UI asks first. */
    Q_INVOKABLE void deleteMissingBook(const QString &bookId);
    /** Reads the library folders and single files (worker); `sourcesLoaded` follows. */
    Q_INVOKABLE void requestSources();
    /**
     * Reads the details of a book for the Book details page on the worker, by
     * book ID and independent of the list, its search and its sort; `detailsLoaded` follows.
     * Read-only. Every answer, a failure too, carries `bookId` and the `requestId` given here, so
     * the caller can ignore answers that are not its current request. Never a full list reload.
     */
    Q_INVOKABLE void requestDetails(const QString &bookId, int requestId);
    /**
     * Checks, on the worker and read-only, whether the original file and the built content of a
     * book are still present (asked when the page opens and by "Check again");
     * `availabilityChecked` follows with `locationText` added (see locationText()). It never
     * starts a rebuild.
     */
    Q_INVOKABLE void checkAvailability(const QString &bookId);

public Q_SLOTS:
    /**
     * The book the queue is building, its percent and whether it waits; an empty id means none.
     * Announces only the rows concerned (the new and the old active book).
     */
    void setActiveJob(const QString &bookId, int percent, bool paused);

Q_SIGNALS:
    void filterChanged();
    void countsChanged();
    /**
     * Answer to requestSources(): `folders` (folderId, path, volumeKind, volumeText, available,
     * books, statusText) and `files` (path, name, volumeKind, volumeText, available, statusText),
     * both ready to show; `moreFiles` single files were not listed. On failure `ok` is false.
     */
    void sourcesLoaded(bool ok, const QVariantList &folders, const QVariantList &files, int moreFiles);
    void viewChanged();
    void sortChanged();
    void countChanged();
    void stateChanged();
    /** Answer to a delete. `bookOpen` is true when it was refused because the reader has the book open. */
    void deleteFinished(bool ok, bool bookOpen);
    /**
     * Answer to requestDetails(). `details` always has bookId, requestId and removed (true when
     * the book no longer exists, false for a read failure); when `ok` it also has title (never
     * empty), author, cover (URL or empty), progress (whole percent, -1 = none), statusText,
     * ready (bool), formatText ("EPUB", empty when unknown), sizeText (translated, empty when 0),
     * language (empty when unknown), originalName (display only, never a path).
     */
    void detailsLoaded(bool ok, const QVariantMap &details);
    /**
     * Answer to checkAvailability(): bookId, originalPresent, contentPresent, available, known,
     * originalName (display only).
     */
    void availabilityChecked(const QVariantMap &result);

private Q_SLOTS:
    void onLoaded(bool ok, const QString &view, const QString &sort, const QVariantList &items);
    void onCountsLoaded(int ready, int queued, int processing, int paused, int failed);
    void onSourcesLoaded(bool ok, const QVariantList &folders, const QVariantList &files, int moreFiles);
    void onBookDeleted(const QString &bookId, bool ok, bool bookOpen);
    void onDetailsLoaded(const QString &bookId, int requestId, bool ok, const QVariantMap &reply);
    void onAvailabilityChecked(const QString &bookId, const QVariantMap &result);

private:
    Q_DISABLE_COPY(LibraryModel)

    void startLoad();
    void applyItems(const QVariantList &items);
    QVariantMap decorate(const QVariantMap &raw) const;
    /** Announces the row of `bookId` (if shown) so the ListView reads its data again. */
    void announceRow(const QString &bookId);
    /** "Device storage" or "SD card" for a stored volume kind. */
    static QString volumeText(const QString &volumeKind);
    /**
     * The location line of a book: "App storage" for a legacy copy, else the volume text, else
     * empty (unknown volume). The one rule behind the details and the availability answers.
     */
    static QString locationText(bool legacy, const QString &volumeKind);
    /** "1.8 MB" or "240 KB" (translated); empty for 0 or less. */
    static QString sizeText(qint64 bytes);

    QThread m_thread;
    LibraryWorker *m_worker;
    QList<QVariantMap> m_items;
    QString m_search;
    QString m_sort;
    QString m_filter;
    QString m_activeId;      ///< The book being built (from the queue); empty when none.
    int m_activePercent;
    bool m_activePaused;
    int m_readyCount;
    int m_totalCount;
    int m_pendingCount;
    int m_failedCount;
    bool m_grid;
    bool m_preferencesRead;
    bool m_requestReadPrefs;
    bool m_userChose;
    bool m_loadInFlight;
    bool m_reloadPending;
    bool m_loaded;
    bool m_loadFailed;
};

#endif

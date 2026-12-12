#ifndef BERRYREADER_PLATFORM_LIBRARYOPSWORKER_H
#define BERRYREADER_PLATFORM_LIBRARYOPSWORKER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QObject>
#include <QtCore/QString>

#include "database.h"
#include "scanthrottle.h"
#include "storagepaths.h"

/**
 * The library operations that are not the queue: the scan of the library
 * sources, adding a book file or a folder, removing a folder, the user's Rebuild and Retry (both
 * only enqueue) and "reset to the book's own details". It lives on its own QThread and owns the
 * "libraryops" connection, so every command runs one at a time: a folder removal never overlaps a
 * scan. A scan stops at its next slice when requestCancel() is set (UI thread, atomic); the caller
 * sets it before it queues a command that must not wait for the scan, and clears it before it queues
 * the next scan. The throttle hook (scanthrottle.h) is the resource governor's: a scan, an
 * added file and the hashing under them are paced and pause with the governor; null means unpaced
 * (tests). Never touches Cascades or QML objects; answers go back through signals.
 */
class LibraryOpsWorker : public QObject
{
    Q_OBJECT

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit LibraryOpsWorker(const QString &storageRoot);

    /** Stops the running scan at its next slice and wakes a governor wait. Any thread. */
    void requestCancel();
    /** Clears the stop request. Call from the thread that queues the next scan (no-op after requestStop). */
    void clearCancel();
    /** Stops the running single-file add (hashing, or a governor wait) and wakes it. Any thread. */
    void requestCancelFile();
    /** Clears the file cancel. Call from the thread that queues the next add (no-op after requestStop). */
    void clearCancelFile();
    /**
     * Shutdown: stops the scan and the file add for good (the flags are never cleared again) and
     * wakes the governor waits. Call from the UI thread BEFORE the blocking "shutdown" invoke, so a
     * governed operation that waits (pause all, background, low memory...) cannot block the exit.
     */
    void requestStop();
    /** Installs the pacing hook for scans and hashing. Call before the first command. */
    void setThrottle(IScanThrottle *throttle);

public Q_SLOTS:
    /** Scans every folder and re-checks every file source. Answers with scanFinished(). */
    void scanAll();
    /** "Choose book": registers one file in place. Answers with fileAdded(). */
    void addFile(const QString &path);
    /** Adds a library folder and scans it. Answers with folderAdded(), then scanFinished(). */
    void addFolder(const QString &path);
    /** Removes a library folder and the books that only live there. Answers with folderRemoved(). */
    void removeFolder(qint64 folderId);
    /** Enqueues a rebuild of a READY book (QueueOps::rebuild). Answers with queueOpDone(0, ...). */
    void rebuild(const QString &bookId);
    /** Enqueues a retry of a FAILED book (QueueOps::retry). Answers with queueOpDone(1, ...). */
    void retry(const QString &bookId);
    /** Reads the book's own details again (BookProcessor::resetDetails). Answers with detailsReset(). */
    void resetDetails(const QString &bookId);
    /** Closes the database connection on this thread. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    /** `booksNew` books were queued, `cancelled` when the scan was stopped, `limitReached` at 5,000 books. */
    void scanFinished(int booksNew, bool cancelled, bool limitReached);
    /**
     * `sourceStatus` is an AddSourceStatus, `registerStatus` a RegisterStatus (valid for
     * kSourceAdded and kSourceError), `bookId` the book the file belongs to, `title` its title.
     */
    void fileAdded(int sourceStatus, int registerStatus, const QString &bookId, const QString &title);
    /** `sourceStatus` is an AddSourceStatus. */
    void folderAdded(int sourceStatus);
    void folderRemoved(bool ok, const QString &error);
    /** `kind` 0 = rebuild, 1 = retry; `result` is a QueueOpResult. */
    void queueOpDone(int kind, const QString &bookId, int result);
    /** `importError` is a core::ImportError (0 when ok). */
    void detailsReset(const QString &bookId, bool ok, int importError);
    /** Books were added, removed or changed: the list should be read again. */
    void libraryChanged();

private:
    bool ensureDatabase();

    StoragePaths m_paths;
    Database m_database;
    QAtomicInt m_cancel;       ///< Scan stop (scanAll, the scan of addFolder).
    QAtomicInt m_fileCancel;   ///< Stop of a single-file add.
    QAtomicInt m_stopped;      ///< Set by requestStop(); the cancel flags then stay set.
    IScanThrottle *m_throttle;
};

#endif

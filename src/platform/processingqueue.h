#ifndef BERRYREADER_PLATFORM_PROCESSINGQUEUE_H
#define BERRYREADER_PLATFORM_PROCESSINGQUEUE_H

#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QTimer>

class GovernedScanThrottle;
class LibraryOpsWorker;
class ProcessingWorker;
class SystemSensors;

/**
 * The UI-thread side of the library and its processing queue, the QML context
 * object `libraryQueue`. It owns two worker threads and never does file or SQLite work itself:
 *
 *  - ProcessingWorker: the ONE book builder. It recovers an interrupted queue at startup, then
 *    builds QUEUED books one at a time, pausing in place when the app leaves the foreground.
 *  - LibraryOpsWorker: the scan of the library folders, adding a file or folder, removing a folder,
 *    Rebuild, Retry and "reset to the book's own details".
 *
 * The scan runs once at start (after the startup recovery finished, so it never races the orphan
 * sweep), when the app returns to the foreground, and on refresh(). Changes reach the list through
 * the coalesced `libraryChanged` signal (one bounded timer), never one signal per job step.
 * Application lifecycle drives the foreground flag of the queue.
 *
 * Resource governor: the build and the scan both run under it (their threads pace
 * themselves, see GovernedPacer); this class feeds it from the UI thread: the foreground flag, "pause
 * all", and the device sensors (SystemSensors, also the SD card returning, which scans again).
 *
 * Progress of the book being built reaches the UI throttled (core::shouldPublishProgress, about 3
 * updates a second, one single-shot timer): `progress` and `activeJobChanged` are the throttled
 * values, so a fast build never floods QML.
 *
 * QML: importFile, addFolder, removeFolder, rebuildBook, retryBook, resetBook, refresh, cancel,
 * setPauseAll; properties busy, rebuilding, resetting, progress, processing, paused, scanning,
 * adding, foreground, pauseAll.
 */
class ProcessingQueue : public QObject
{
    Q_OBJECT
    /** True while a short library command (add, remove, rebuild, retry, reset) is on its way. */
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /** True while the running command is a rebuild or a retry being queued. Changes with `busy`. */
    Q_PROPERTY(bool rebuilding READ rebuilding NOTIFY busyChanged)
    /** True while the running command is "reset to the book's own details". Changes with `busy`. */
    Q_PROPERTY(bool resetting READ resetting NOTIFY busyChanged)
    /** Progress of the book being built, 0..100; 0 when none. */
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    /** True while the queue worker builds a book. */
    Q_PROPERTY(bool processing READ processing NOTIFY processingChanged)
    /** True while the build is paused (app in the background, or "pause all"). */
    Q_PROPERTY(bool paused READ paused NOTIFY processingChanged)
    /** True while a library scan runs. */
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    /** True from "Choose book" or "Choose folder" until the add finished (hashing and registering). */
    Q_PROPERTY(bool adding READ adding NOTIFY addingChanged)
    /** True while the app is on screen (full screen); false for thumbnail, invisible and asleep. */
    Q_PROPERTY(bool foreground READ foreground NOTIFY foregroundChanged)
    /** True after setPauseAll(true): the user paused every build. */
    Q_PROPERTY(bool pauseAll READ pauseAll NOTIFY pauseAllChanged)

public:
    /** @param storageRoot app data directory (StoragePaths::defaultRoot() in the app) */
    explicit ProcessingQueue(const QString &storageRoot, QObject *parent = 0);
    /** Stops the build (the job goes back to the queue) and both worker threads (waits for them). */
    ~ProcessingQueue();

    bool busy() const;
    bool rebuilding() const;
    bool resetting() const;
    int progress() const;
    bool processing() const;
    bool paused() const;
    bool scanning() const;
    bool adding() const;
    bool foreground() const;
    bool pauseAll() const;

    /** "Choose book": registers the file in place (never copied). False for an empty path. */
    Q_INVOKABLE bool importFile(const QString &path);
    /** Adds a library folder and scans it. False for an empty path. */
    Q_INVOKABLE bool addFolder(const QString &path);
    /** Removes a library folder (after the user's confirmation). The book files are never touched. */
    Q_INVOKABLE bool removeFolder(qint64 folderId);
    /** Puts a READY book in the queue to be built again; the old copy is kept until the new one is ready. */
    Q_INVOKABLE bool rebuildBook(const QString &bookId);
    /** Puts a FAILED book back in the queue (resets its attempts). */
    Q_INVOKABLE bool retryBook(const QString &bookId);
    /** "Reset to the book's own details": every field is read from the book file again. */
    Q_INVOKABLE bool resetBook(const QString &bookId);
    /** Scans the library folders now (manual Refresh). Ignored while a folder is being removed. */
    Q_INVOKABLE void refresh();
    /** Stops a running scan. */
    Q_INVOKABLE void cancel();
    /** Pauses or resumes every build ("pause all"). */
    Q_INVOKABLE void setPauseAll(bool paused);

    /** The queue worker (for the self-tests and the resource governor). */
    ProcessingWorker *worker() const;

Q_SIGNALS:
    void busyChanged();
    void progressChanged();
    void processingChanged();
    void scanningChanged();
    void addingChanged();
    void foregroundChanged();
    void pauseAllChanged();
    /**
     * The book being built, its throttled percent (0..100) and whether the build waits. An empty
     * `bookId` means no book is being built. Sent when the book changes, when it pauses or resumes,
     * and at most about three times a second while the percent moves; the list updates that one row.
     */
    void activeJobChanged(const QString &bookId, int percent, bool paused);
    /** Books were added, removed or changed. Coalesced: at most about two per second. */
    void libraryChanged();
    /** The file is already in the library; the UI may offer to open `existingBookId`. */
    void duplicateFound(const QString &existingBookId, const QString &title);
    /** A book was added to the library and queued. */
    void added(const QString &bookId);
    /** The book was put in the queue (rebuild or retry). */
    void queued(const QString &bookId);
    /** The book's own details were read again. */
    void rebuilt(const QString &bookId);
    /** A command failed; `reason` is translated and may be shown. */
    void failed(const QString &reason);
    /** The library limit was reached during a scan or an add. */
    void limitReached();
    void cancelled();

private Q_SLOTS:
    void onRecoveryFinished();
    void onJobStarted(const QString &bookId);
    void onJobProgress(const QString &bookId, int percent);
    void onJobPausedChanged(const QString &bookId, bool paused);
    void onJobFinished(const QString &bookId, int runEnd);
    void onQueueIdle();
    void onScanFinished(int booksNew, bool cancelled, bool limitReached);
    void onFileAdded(int sourceStatus, int registerStatus, const QString &bookId, const QString &title);
    void onFolderAdded(int sourceStatus);
    void onFolderRemoved(bool ok, const QString &error);
    void onQueueOpDone(int kind, const QString &bookId, int result);
    void onDetailsReset(const QString &bookId, bool ok, int importError);
    void onOpsChanged();
    void onChangeTimer();
    void onProgressTimer();
    void onAppBackground();
    void onAppForeground();
    void onSdCardMounted();

private:
    Q_DISABLE_COPY(ProcessingQueue)

    /** A library command asked for before the startup recovery finished (held, then sent in order). */
    struct HeldCommand {
        HeldCommand() : kind(0), folderId(0) {}
        int kind;
        QString text;
        qint64 folderId;
    };
    enum { kHeldFile = 0, kHeldFolder = 1, kHeldRemove = 2, kMaxHeldCommands = 64 };

    bool hold(int kind, const QString &text, qint64 folderId);
    void releaseHeld();
    void dispatchFile(const QString &path);
    void dispatchFolder(const QString &path);
    void dispatchRemoval(qint64 folderId);
    void addingBegin();
    void addingEnd();
    void begin(int kind);
    void end();
    void startScan();
    void requestListRefresh();
    void publishActive(bool force);

    QThread m_opsThread;
    GovernedScanThrottle *m_scanThrottle;   ///< The scan's and the hasher's governor hook.
    SystemSensors *m_sensors;               ///< Battery and SD card (UI thread), feeds the governor.
    LibraryOpsWorker *m_ops;
    ProcessingWorker *m_worker;
    QTimer m_changeTimer;
    QTimer m_progressTimer;   ///< The one timer of the progress throttle.
    QElapsedTimer m_progressClock;
    QList<HeldCommand> m_held;   ///< Adds and removals asked for before the recovery finished (bounded).
    QString m_activeBook;     ///< The book being built; empty when none.
    int m_progressPending;    ///< Latest percent of the build (not yet shown).
    int m_progressShown;      ///< Percent last published, -1 when none.
    int m_pending;            ///< Commands in flight.
    int m_kind;               ///< 0 other, 1 rebuild or retry, 2 reset (the last one started).
    int m_removals;           ///< Folder removals in flight: no scan starts while it is above 0.
    int m_adding;             ///< addFile / addFolder commands in flight (held ones included).
    int m_progress;
    bool m_processing;
    bool m_paused;
    bool m_scanning;
    bool m_recovered;
    bool m_scanWanted;        ///< One scan is pending (recovery, removal or Pause all).
    bool m_wasBackground;
    bool m_changePending;
    bool m_foreground;
    bool m_pauseAll;
};

#endif

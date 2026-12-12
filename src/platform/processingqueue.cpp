#include "processingqueue.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QUrl>

#include <bb/cascades/Application>

#include "bookregistrar.h"
#include "core/importpolicy.h"
#include "core/librarypolicy.h"
#include "core/scanstart.h"
#include "governedpacer.h"
#include "importtext.h"
#include "libraryopsworker.h"
#include "librarysourcemanager.h"
#include "processingworker.h"
#include "queueops.h"
#include "systemsensors.h"

namespace {

/** Interval that merges the many small changes of a busy queue into one list refresh. */
const int kChangeCoalesceMs = 500;

enum CommandKind { kKindOther = 0, kKindRebuild = 1, kKindReset = 2 };

} // namespace

ProcessingQueue::ProcessingQueue(const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_scanThrottle(new GovernedScanThrottle(StoragePaths(storageRoot).sharedRoot()))
    , m_sensors(new SystemSensors(this))
    , m_ops(new LibraryOpsWorker(storageRoot))
    , m_worker(new ProcessingWorker(storageRoot, this))
    , m_progressPending(0)
    , m_progressShown(-1)
    , m_pending(0)
    , m_kind(kKindOther)
    , m_removals(0)
    , m_adding(0)
    , m_progress(0)
    , m_processing(false)
    , m_paused(false)
    , m_scanning(false)
    , m_recovered(false)
    , m_scanWanted(true)
    , m_wasBackground(false)
    , m_changePending(false)
    , m_foreground(true)
    , m_pauseAll(false)
{
    m_ops->setThrottle(m_scanThrottle);   // before the thread starts: the scan runs under the governor
    m_ops->moveToThread(&m_opsThread);
    connect(m_sensors, SIGNAL(sdCardMounted()), this, SLOT(onSdCardMounted()));
    m_sensors->setActive(true);
    connect(m_ops, SIGNAL(scanFinished(int, bool, bool)), this, SLOT(onScanFinished(int, bool, bool)));
    connect(m_ops, SIGNAL(fileAdded(int, int, QString, QString)),
            this, SLOT(onFileAdded(int, int, QString, QString)));
    connect(m_ops, SIGNAL(folderAdded(int)), this, SLOT(onFolderAdded(int)));
    connect(m_ops, SIGNAL(folderRemoved(bool, QString)), this, SLOT(onFolderRemoved(bool, QString)));
    connect(m_ops, SIGNAL(queueOpDone(int, QString, int)), this, SLOT(onQueueOpDone(int, QString, int)));
    connect(m_ops, SIGNAL(detailsReset(QString, bool, int)), this, SLOT(onDetailsReset(QString, bool, int)));
    connect(m_ops, SIGNAL(libraryChanged()), this, SLOT(onOpsChanged()));
    m_opsThread.start(QThread::LowPriority);

    connect(m_worker, SIGNAL(recoveryFinished()), this, SLOT(onRecoveryFinished()));
    connect(m_worker, SIGNAL(jobStarted(QString)), this, SLOT(onJobStarted(QString)));
    connect(m_worker, SIGNAL(jobProgress(QString, int)), this, SLOT(onJobProgress(QString, int)));
    connect(m_worker, SIGNAL(jobPausedChanged(QString, bool)), this, SLOT(onJobPausedChanged(QString, bool)));
    connect(m_worker, SIGNAL(jobFinished(QString, int)), this, SLOT(onJobFinished(QString, int)));
    connect(m_worker, SIGNAL(queueIdle()), this, SLOT(onQueueIdle()));

    m_changeTimer.setSingleShot(true);
    m_changeTimer.setInterval(kChangeCoalesceMs);
    connect(&m_changeTimer, SIGNAL(timeout()), this, SLOT(onChangeTimer()));
    m_progressTimer.setSingleShot(true);
    m_progressTimer.setInterval(berryreader::core::kProgressMinIntervalMs);
    connect(&m_progressTimer, SIGNAL(timeout()), this, SLOT(onProgressTimer()));

    // Thumbnail, invisible and asleep all mean "not on screen": the build pauses in place. The
    // return to full screen resumes it and scans, because files may have changed meanwhile.
    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (app) {
        connect(app, SIGNAL(thumbnail()), this, SLOT(onAppBackground()));
        connect(app, SIGNAL(invisible()), this, SLOT(onAppBackground()));
        connect(app, SIGNAL(asleep()), this, SLOT(onAppBackground()));
        connect(app, SIGNAL(fullscreen()), this, SLOT(onAppForeground()));
        connect(app, SIGNAL(awake()), this, SLOT(onAppForeground()));
    }
    // The recovery runs first on the queue thread; the scan waits for recoveryFinished().
    m_worker->start(QThread::LowPriority);
}

ProcessingQueue::~ProcessingQueue()
{
    // Set directly from this thread (atomic) and BEFORE anything blocks: the ops thread may be inside
    // a governed wait, and the blocking "shutdown" below is queued behind that command.
    m_ops->requestStop();
    m_worker->requestStop();
    m_worker->wait();
    QMetaObject::invokeMethod(m_ops, "shutdown", Qt::BlockingQueuedConnection);
    m_opsThread.quit();
    m_opsThread.wait();
    delete m_ops;
    delete m_scanThrottle;   // after the scan thread ended
    // m_sensors and m_worker are children of this object: it is deleted after the thread ended.
}

bool ProcessingQueue::busy() const { return m_pending > 0; }
bool ProcessingQueue::rebuilding() const { return m_pending > 0 && m_kind == kKindRebuild; }
bool ProcessingQueue::resetting() const { return m_pending > 0 && m_kind == kKindReset; }
int ProcessingQueue::progress() const { return m_progress; }
bool ProcessingQueue::processing() const { return m_processing; }
bool ProcessingQueue::paused() const { return m_processing && m_paused; }
bool ProcessingQueue::scanning() const { return m_scanning; }
bool ProcessingQueue::adding() const { return m_adding > 0; }

void ProcessingQueue::addingBegin()
{
    if (m_adding++ == 0) {
        emit addingChanged();
    }
}

void ProcessingQueue::addingEnd()
{
    if (m_adding > 0 && --m_adding == 0) {
        emit addingChanged();
    }
}
bool ProcessingQueue::foreground() const { return m_foreground; }
bool ProcessingQueue::pauseAll() const { return m_pauseAll; }
ProcessingWorker *ProcessingQueue::worker() const { return m_worker; }

void ProcessingQueue::begin(int kind)
{
    const bool wasBusy = busy();
    ++m_pending;
    m_kind = kind;
    if (!wasBusy) {
        emit busyChanged();
    }
}

void ProcessingQueue::end()
{
    if (m_pending > 0) {
        --m_pending;
    }
    if (m_pending == 0) {
        m_kind = kKindOther;
        emit busyChanged();
    }
}

bool ProcessingQueue::importFile(const QString &path)
{
    QString local = path;
    if (local.startsWith(QLatin1String("file://"))) {
        local = QUrl(local).toLocalFile();
    }
    if (local.isEmpty()) {
        return false;
    }
    if (!m_recovered) {
        if (!hold(kHeldFile, local, 0)) {
            return false;
        }
        addingBegin();
        return true;
    }
    begin(kKindOther);
    addingBegin();
    dispatchFile(local);
    return true;
}

void ProcessingQueue::dispatchFile(const QString &path)
{
    m_ops->clearCancelFile();
    QMetaObject::invokeMethod(m_ops, "addFile", Qt::QueuedConnection, Q_ARG(QString, path));
}

void ProcessingQueue::dispatchFolder(const QString &path)
{
    m_ops->clearCancel();
    QMetaObject::invokeMethod(m_ops, "addFolder", Qt::QueuedConnection, Q_ARG(QString, path));
}

void ProcessingQueue::dispatchRemoval(qint64 folderId)
{
    QMetaObject::invokeMethod(m_ops, "removeFolder", Qt::QueuedConnection, Q_ARG(qint64, folderId));
}

bool ProcessingQueue::hold(int kind, const QString &text, qint64 folderId)
{
    // The startup recovery removes the cover and library folders that have no row
    // in its snapshot, so a book registered before it finished could lose its cover. The command
    // waits (bounded) and is sent, in order, by onRecoveryFinished(). The UI shows busy meanwhile.
    if (m_held.size() >= kMaxHeldCommands) {
        return false;
    }
    HeldCommand command;
    command.kind = kind;
    command.text = text;
    command.folderId = folderId;
    m_held.append(command);
    begin(kKindOther);
    if (kind == kHeldRemove) {
        ++m_removals;
        m_ops->requestCancel();   // a scan that is already queued stops at its first slice
    }
    return true;
}

void ProcessingQueue::releaseHeld()
{
    const QList<HeldCommand> held = m_held;
    m_held.clear();
    for (int i = 0; i < held.size(); ++i) {
        const HeldCommand &c = held.at(i);
        if (c.kind == kHeldFile) {
            dispatchFile(c.text);
        } else if (c.kind == kHeldFolder) {
            dispatchFolder(c.text);
        } else {
            dispatchRemoval(c.folderId);
        }
    }
}

bool ProcessingQueue::addFolder(const QString &path)
{
    if (path.isEmpty()) {
        return false;
    }
    if (!m_recovered) {
        if (!hold(kHeldFolder, path, 0)) {
            return false;
        }
        addingBegin();
        return true;
    }
    begin(kKindOther);
    addingBegin();
    dispatchFolder(path);
    return true;
}

bool ProcessingQueue::removeFolder(qint64 folderId)
{
    if (!m_recovered) {
        return hold(kHeldRemove, QString(), folderId);
    }
    begin(kKindOther);
    ++m_removals;
    // A running scan stops at its next slice, so the removal does not wait for the whole scan.
    m_ops->requestCancel();
    dispatchRemoval(folderId);
    return true;
}

bool ProcessingQueue::rebuildBook(const QString &bookId)
{
    if (bookId.isEmpty()) {
        return false;
    }
    begin(kKindRebuild);
    QMetaObject::invokeMethod(m_ops, "rebuild", Qt::QueuedConnection, Q_ARG(QString, bookId));
    return true;
}

bool ProcessingQueue::retryBook(const QString &bookId)
{
    if (bookId.isEmpty()) {
        return false;
    }
    begin(kKindRebuild);
    QMetaObject::invokeMethod(m_ops, "retry", Qt::QueuedConnection, Q_ARG(QString, bookId));
    return true;
}

bool ProcessingQueue::resetBook(const QString &bookId)
{
    if (bookId.isEmpty()) {
        return false;
    }
    begin(kKindReset);
    QMetaObject::invokeMethod(m_ops, "resetDetails", Qt::QueuedConnection, Q_ARG(QString, bookId));
    return true;
}

void ProcessingQueue::refresh()
{
    if (!m_recovered) {
        m_scanWanted = true;   // runs right after the startup recovery
        return;
    }
    startScan();
}

void ProcessingQueue::onSdCardMounted()
{
    // Books on the card may be available again (a queued book waits for its file): scan, which
    // re-checks every source and wakes the queue for what it finds.
    qDebug() << "[queue] SD card mounted: scanning";
    refresh();
}

void ProcessingQueue::startScan()
{
    // One decision for every start site (refresh, foreground return, SD mount, recovery and removal
    // replays, Pause all released). A scan that would start behind "Pause all" would sleep in the
    // governor throttle with `scanning` true, so it is deferred into the single m_scanWanted slot.
    berryreader::core::ScanStartState state;
    state.recovered = m_recovered;
    state.removalActive = m_removals > 0;
    state.scanning = m_scanning;
    state.pauseAll = m_pauseAll;
    switch (berryreader::core::decideScanStart(state)) {
    case berryreader::core::kScanDefer:
        m_scanWanted = true;   // runs when the recovery or removal ended or Pause all is released
        return;
    case berryreader::core::kScanIgnore:
        return;   // the scan that runs already covers this request
    case berryreader::core::kScanStartNow:
        break;
    }
    m_scanning = true;
    emit scanningChanged();
    m_ops->clearCancel();
    QMetaObject::invokeMethod(m_ops, "scanAll", Qt::QueuedConnection);
}

void ProcessingQueue::cancel()
{
    // The Cancel button: the scan and a single-file add that waits or hashes.
    m_ops->requestCancel();
    m_ops->requestCancelFile();
}

void ProcessingQueue::setPauseAll(bool paused)
{
    m_worker->setPauseAll(paused);
    if (paused != m_pauseAll) {
        m_pauseAll = paused;
        emit pauseAllChanged();
    }
    if (m_processing) {
        m_paused = m_worker->isPaused();
        emit processingChanged();
        publishActive(true);
        requestListRefresh();
    }
    if (!paused && m_scanWanted && m_recovered && m_removals == 0) {
        // The one scan that was deferred behind Pause all runs now (startScan decides again).
        m_scanWanted = false;
        startScan();
    }
}

void ProcessingQueue::publishActive(bool force)
{
    // The percent shown moves only through this one place, so `progress` and the row agree.
    const qint64 elapsed = m_progressClock.isValid() ? m_progressClock.elapsed() : -1;
    const bool publish = force || berryreader::core::shouldPublishProgress(
        m_progressShown, m_progressPending, elapsed, berryreader::core::kProgressMinIntervalMs);
    if (!publish) {
        if (!m_progressTimer.isActive() && m_progressPending != m_progressShown) {
            m_progressTimer.start();   // one trailing update, so the last value is never lost
        }
        return;
    }
    m_progressTimer.stop();
    m_progressShown = m_progressPending;
    m_progressClock.start();
    if (m_progress != m_progressShown) {
        m_progress = m_progressShown;
        emit progressChanged();
    }
    emit activeJobChanged(m_activeBook, m_progressShown < 0 ? 0 : m_progressShown, m_processing && m_paused);
}

void ProcessingQueue::onProgressTimer()
{
    publishActive(false);
}

void ProcessingQueue::requestListRefresh()
{
    if (m_changeTimer.isActive()) {
        m_changePending = true;
        return;
    }
    emit libraryChanged();
    m_changePending = false;
    m_changeTimer.start();
}

void ProcessingQueue::onChangeTimer()
{
    if (m_changePending) {
        m_changePending = false;
        emit libraryChanged();
        m_changeTimer.start();
    }
}

void ProcessingQueue::onOpsChanged()
{
    m_worker->wake();   // a new job may be waiting
    requestListRefresh();
}

void ProcessingQueue::onRecoveryFinished()
{
    m_recovered = true;
    releaseHeld();
    requestListRefresh();
    if (m_scanWanted) {
        m_scanWanted = false;
        startScan();
    }
}

void ProcessingQueue::onJobStarted(const QString &bookId)
{
    m_processing = true;
    m_paused = m_worker->isPaused();
    m_activeBook = bookId;
    m_progressPending = 0;
    m_progressShown = -1;   // the first value of a book is always published
    emit processingChanged();
    publishActive(true);
    requestListRefresh();
}

void ProcessingQueue::onJobProgress(const QString &bookId, int percent)
{
    if (bookId != m_activeBook) {
        return;   // a late step of an earlier job
    }
    m_progressPending = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    publishActive(false);
}

void ProcessingQueue::onJobPausedChanged(const QString &, bool paused)
{
    m_paused = paused;
    emit processingChanged();
    publishActive(true);
    requestListRefresh();
}

void ProcessingQueue::onJobFinished(const QString &, int)
{
    requestListRefresh();
}

void ProcessingQueue::onQueueIdle()
{
    m_progressTimer.stop();
    const bool wasActive = !m_activeBook.isEmpty();
    m_activeBook.clear();
    m_progressPending = 0;
    m_progressShown = -1;
    if (m_processing || m_progress != 0) {
        m_processing = false;
        m_paused = false;
        m_progress = 0;
        emit processingChanged();
        emit progressChanged();
    }
    if (wasActive) {
        emit activeJobChanged(QString(), 0, false);   // no book is being built any more
    }
    requestListRefresh();
}

void ProcessingQueue::onScanFinished(int booksNew, bool wasCancelled, bool limit)
{
    m_scanning = false;
    emit scanningChanged();
    if (booksNew > 0) {
        m_worker->wake();
    }
    if (limit) {
        emit limitReached();
    }
    Q_UNUSED(wasCancelled);
}

void ProcessingQueue::onFileAdded(int sourceStatus, int registerStatus, const QString &bookId,
                                  const QString &title)
{
    end();
    addingEnd();
    switch (static_cast<AddSourceStatus>(sourceStatus)) {
    case kSourceAdded:
        if (bookId.isEmpty()) {
            // Never act on an empty id (an error status carries none).
            emit failed(tr("The book could not be added to the library."));
        } else if (registerStatus == kRegisteredDuplicate) {
            emit duplicateFound(bookId, title);
        } else {
            emit added(bookId);
            m_worker->wake();
        }
        break;
    case kSourceAlreadyKnown:
        emit failed(tr("This book is already in the library."));
        break;
    case kSourceLimit:
        emit limitReached();
        emit failed(tr("The library is full."));
        break;
    case kSourceBadPath:
        emit failed(ImportText::errorText(berryreader::core::kImportErrorSourceUnreadable));
        break;
    case kSourceBadVolume:
        emit failed(tr("Choose a book in the device storage or on the SD card."));
        break;
    case kSourceUnsupported:
        emit failed(ImportText::errorText(berryreader::core::kImportErrorUnsupportedFormat));
        break;
    case kSourceCancelled:
        emit cancelled();
        break;
    case kSourceOverlaps:
    case kSourceError:
        emit failed(tr("The book could not be added to the library."));
        break;
    }
}

void ProcessingQueue::onFolderAdded(int sourceStatus)
{
    // The worker scans the folder right after this signal (and always ends with scanFinished), so
    // `scanning` goes true in the same slot that ends `adding`: no frame shows neither flag.
    if (static_cast<AddSourceStatus>(sourceStatus) == kSourceAdded) {
        m_scanning = true;
        emit scanningChanged();
    }
    end();
    addingEnd();
    switch (static_cast<AddSourceStatus>(sourceStatus)) {
    case kSourceAdded:
        break;
    case kSourceLimit:
        emit limitReached();
        emit failed(tr("The library is full."));
        break;
    case kSourceBadVolume:
        emit failed(tr("Choose a folder in the device storage or on the SD card."));
        break;
    case kSourceOverlaps:
        emit failed(tr("This folder is already part of the library."));
        break;
    default:
        emit failed(tr("The folder could not be added to the library."));
        break;
    }
}

void ProcessingQueue::onFolderRemoved(bool ok, const QString &)
{
    end();
    if (m_removals > 0) {
        --m_removals;
    }
    if (!ok) {
        emit failed(tr("The folder could not be removed. A book of the folder may be open."));
    }
    // A scan that was asked for during the removal runs now.
    if (m_removals == 0 && m_scanWanted && m_recovered) {
        m_scanWanted = false;
        startScan();
    }
}

void ProcessingQueue::onQueueOpDone(int, const QString &bookId, int result)
{
    end();
    switch (static_cast<QueueOpResult>(result)) {
    case kQueueOpOk:
        emit queued(bookId);
        m_worker->wake();
        break;
    case kQueueOpOpenBook:
        emit failed(tr("Close the book before building it again."));
        break;
    case kQueueOpNoBook:
        emit failed(ImportText::errorText(berryreader::core::kImportErrorNoSuchBook));
        break;
    case kQueueOpNotAllowed:
        emit failed(tr("This book cannot be put in the queue now."));
        break;
    case kQueueOpError:
        emit failed(tr("The library database could not be updated."));
        break;
    }
}

void ProcessingQueue::onDetailsReset(const QString &bookId, bool ok, int importError)
{
    const bool wasReset = m_kind == kKindReset;
    end();
    if (ok) {
        if (wasReset) {
            emit rebuilt(bookId);
        }
    } else {
        emit failed(ImportText::errorText(importError));
    }
}

void ProcessingQueue::onAppBackground()
{
    m_wasBackground = true;
    m_worker->setForeground(false);
    m_sensors->setActive(false);   // no backstop timer while nothing is on screen
    m_paused = m_processing;
    if (m_foreground) {
        m_foreground = false;
        emit foregroundChanged();   // the spinner stops at once: nothing animates off screen
    }
    if (m_processing) {
        emit processingChanged();
        publishActive(true);
    }
}

void ProcessingQueue::onAppForeground()
{
    m_worker->setForeground(true);
    m_sensors->setActive(true);
    if (!m_foreground) {
        m_foreground = true;
        emit foregroundChanged();
    }
    if (m_processing) {
        m_paused = m_worker->isPaused();
        emit processingChanged();
        publishActive(true);
    }
    if (m_wasBackground) {
        m_wasBackground = false;
        refresh();   // files may have changed while the app was away
    }
}

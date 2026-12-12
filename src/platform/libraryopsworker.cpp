#include "libraryopsworker.h"

#include <QtCore/QDebug>

#include "bookprocessor.h"
#include "governorcontrol.h"
#include "bookrepository.h"
#include "core/importpolicy.h"
#include "libraryfolderrepository.h"
#include "libraryscanner.h"
#include "librarysourcemanager.h"
#include "libraryvolumes.h"
#include "queueops.h"

using namespace berryreader::core;

namespace {

/** Announces a governed stretch of work to the throttle and ends it on every path. */
class GovernedWork
{
public:
    GovernedWork(IScanThrottle *throttle, const QAtomicInt *cancel) : m_throttle(throttle)
    {
        if (m_throttle) {
            m_throttle->beginWork(cancel);
        }
    }
    ~GovernedWork()
    {
        if (m_throttle) {
            m_throttle->endWork();
        }
    }

private:
    GovernedWork(const GovernedWork &);
    GovernedWork &operator=(const GovernedWork &);
    IScanThrottle *m_throttle;
};

} // namespace

LibraryOpsWorker::LibraryOpsWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
    , m_database("libraryops")
    , m_cancel(0)
    , m_fileCancel(0)
    , m_stopped(0)
    , m_throttle(0)
{
}

void LibraryOpsWorker::requestCancel()
{
    m_cancel.fetchAndStoreOrdered(1);
    GovernorControl::instance().wake();   // after the flag: a governor wait sees it
}

void LibraryOpsWorker::clearCancel()
{
    if (int(m_stopped) == 0) {
        m_cancel.fetchAndStoreOrdered(0);
    }
}

void LibraryOpsWorker::requestCancelFile()
{
    m_fileCancel.fetchAndStoreOrdered(1);
    GovernorControl::instance().wake();
}

void LibraryOpsWorker::clearCancelFile()
{
    if (int(m_stopped) == 0) {
        m_fileCancel.fetchAndStoreOrdered(0);
    }
}

void LibraryOpsWorker::requestStop()
{
    m_stopped.fetchAndStoreOrdered(1);
    m_cancel.fetchAndStoreOrdered(1);
    m_fileCancel.fetchAndStoreOrdered(1);
    GovernorControl::instance().wake();
}

void LibraryOpsWorker::setThrottle(IScanThrottle *throttle)
{
    m_throttle = throttle;
}

bool LibraryOpsWorker::ensureDatabase()
{
    QString error;
    if (m_database.isOpen() || m_database.open(m_paths.databaseFile(), &error)) {
        return true;
    }
    qWarning() << "[libraryops] cannot open the database:" << error;
    return false;
}

void LibraryOpsWorker::scanAll()
{
    if (!ensureDatabase()) {
        emit scanFinished(0, false, false);
        return;
    }
    GovernedWork governed(m_throttle, &m_cancel);
    const ScanSummary summary =
        LibraryScanner(m_paths, m_database.connectionName()).scanAll(&m_cancel, m_throttle, 0);
    qDebug("[libraryops] scan: listed=%d hashed=%d new=%d dup=%d cancelled=%d ms=%d",
           summary.filesListed, summary.filesHashed, summary.booksRegistered, summary.duplicates,
           summary.cancelled ? 1 : 0, static_cast<int>(summary.totalMs));
    emit scanFinished(summary.booksRegistered + summary.failedBooks, summary.cancelled,
                      summary.limitReached);
    if (summary.booksRegistered > 0 || summary.failedBooks > 0 || summary.relinked > 0) {
        emit libraryChanged();
    }
}

void LibraryOpsWorker::addFile(const QString &path)
{
    if (!ensureDatabase()) {
        emit fileAdded(kSourceError, kRegisterError, QString(), QString());
        return;
    }
    // A file is not stopped by the scan's cancel request (removing a folder must not cancel it), but
    // it has its own flag: under the governor it may wait for a long time (pause all, background...),
    // so the user (Cancel) and the shutdown must be able to end it.
    GovernedWork governed(m_throttle, &m_fileCancel);
    const AddBookOutcome out = LibrarySourceManager(m_paths, m_database.connectionName(),
                                                    LibraryVolumes())
                                   .addBookFile(path, &m_fileCancel, m_throttle);
    QString title;
    if (!out.registration.bookId.isEmpty()) {
        BookRecord record;
        bool found = false;
        QString error;
        if (BookRepository(m_database.connectionName())
                .findById(out.registration.bookId, &found, &record, &error) && found) {
            title = record.title;
        }
    }
    emit fileAdded(out.status, out.registration.status, out.registration.bookId, title);
    emit libraryChanged();
}

void LibraryOpsWorker::addFolder(const QString &path)
{
    if (!ensureDatabase()) {
        emit folderAdded(kSourceError);
        return;
    }
    const QString connection = m_database.connectionName();
    const AddFolderOutcome out = LibrarySourceManager(m_paths, connection, LibraryVolumes())
                                     .addFolder(path);
    // Numbers only: no folder name or path in the log.
    qDebug("[libraryops] add folder: status=%d folderId=%lld", static_cast<int>(out.status),
           static_cast<long long>(out.folderId));
    emit folderAdded(out.status);
    if (out.status != kSourceAdded) {
        return;
    }
    LibraryFolderRepository folders(connection);
    QList<LibraryFolderRecord> rows;
    QString error;
    if (!folders.listFolders(&rows, &error)) {
        qWarning() << "[libraryops] folder list:" << error;
        // The queue set `scanning` at folderAdded: every kSourceAdded must end in one scanFinished.
        emit scanFinished(0, false, false);
        return;
    }
    bool scanned = false;
    for (int i = 0; i < rows.size(); ++i) {
        if (rows.at(i).folderId == out.folderId) {
            GovernedWork governed(m_throttle, &m_cancel);
            const ScanSummary summary =
                LibraryScanner(m_paths, connection).scanFolder(rows.at(i), &m_cancel, m_throttle, 0);
            emit scanFinished(summary.booksRegistered + summary.failedBooks, summary.cancelled,
                              summary.limitReached);
            scanned = true;
            break;
        }
    }
    if (!scanned) {
        emit scanFinished(0, false, false);   // folder row not found: release `scanning` too
    }
    emit libraryChanged();
}

void LibraryOpsWorker::removeFolder(qint64 folderId)
{
    if (!ensureDatabase()) {
        emit folderRemoved(false, "no database");
        return;
    }
    QString error;
    const bool ok = LibrarySourceManager(m_paths, m_database.connectionName(), LibraryVolumes())
                        .removeFolder(folderId, 0, &error);
    if (!ok) {
        qWarning() << "[libraryops] folder not removed:" << error;
    }
    emit folderRemoved(ok, error);
    emit libraryChanged();
}

void LibraryOpsWorker::rebuild(const QString &bookId)
{
    QString error;
    const QueueOpResult result = ensureDatabase()
        ? QueueOps(m_paths, m_database.connectionName()).rebuild(bookId, &error) : kQueueOpError;
    if (result == kQueueOpError) {
        qWarning() << "[libraryops] rebuild not queued:" << error;
    }
    emit queueOpDone(0, bookId, result);
    emit libraryChanged();
}

void LibraryOpsWorker::retry(const QString &bookId)
{
    QString error;
    const QueueOpResult result = ensureDatabase()
        ? QueueOps(m_paths, m_database.connectionName()).retry(bookId, &error) : kQueueOpError;
    if (result == kQueueOpError) {
        qWarning() << "[libraryops] retry not queued:" << error;
    }
    emit queueOpDone(1, bookId, result);
    emit libraryChanged();
}

void LibraryOpsWorker::resetDetails(const QString &bookId)
{
    if (!ensureDatabase()) {
        emit detailsReset(bookId, false, kImportErrorDatabase);
        return;
    }
    QAtomicInt noCancel(0);
    const BookProcessOutcome out =
        BookProcessor(m_paths, m_database.connectionName()).resetDetails(bookId, &noCancel);
    const bool ok = out.status == kImportDone;
    if (!ok) {
        qWarning() << "[libraryops] details not reset:" << out.detail;
    }
    emit detailsReset(bookId, ok, ok ? 0 : static_cast<int>(out.error));
    emit libraryChanged();
}

void LibraryOpsWorker::shutdown()
{
    m_database.close();
}

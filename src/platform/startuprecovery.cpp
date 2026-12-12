#include "startuprecovery.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include <set>
#include <string>
#include <vector>

#include "bbifintegrity.h"
#include "bbifprep.h"
#include "bookrepository.h"
#include "core/bbifformat.h"
#include "core/importpolicy.h"
#include "core/jobqueue.h"
#include "core/queuerecovery.h"
#include "importjob.h"
#include "jobrepository.h"

using namespace berryreader::core;

namespace {

/** Most book rows read at startup: the 5,000 book limit with some room. */
const int kMaxBooksAtStart = 6000;

bool stopped(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
}

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/** Applies one planned action of an interrupted job in ONE transaction (books row and job row). */
bool applyJobAction(const QString &connection, const RecoveryAction &action, QString *error)
{
    QSqlDatabase db = QSqlDatabase::database(connection, false);
    if (!db.transaction()) {
        *error = "cannot start a transaction: " + db.lastError().text();
        return false;
    }
    BookRepository books(connection);
    JobRepository jobs(connection);
    const QString bookId = QString::fromStdString(action.bookId);
    const bool fail = action.kind == kRecoveryFail;
    const QString code = QString::fromStdString(action.errorCode);
    bool ok = books.updateState(bookId, fail ? kBookFailed : kBookQueued, fail ? code : QString(), 0,
                                error) &&
              books.updateAttempts(bookId, action.newAttemptCount, code, error) &&
              jobs.updateJob(static_cast<qint64>(action.jobId), fail ? kBookFailed : kBookQueued,
                             QString(), action.newAttemptCount, code, QString(), error);
    if (ok && !db.commit()) {
        *error = "commit failed: " + db.lastError().text();
        ok = false;
    }
    if (!ok) {
        db.rollback();
    }
    return ok;
}

/** The names (files and folders, hidden ones too) directly inside `path`. */
QStringList namesIn(const QString &path)
{
    return QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

/** Removes the folders of `root` whose name is a book id that no book row has; other names stay. */
int removeOrphanBookFolders(const QString &root, const QSet<QString> &known)
{
    int removed = 0;
    const QStringList names = namesIn(root);
    for (int i = 0; i < names.size(); ++i) {
        const QString &name = names.at(i);
        // Only a folder that looks like ours (a UUID) and has no book is removed: anything else in
        // the shared folder belongs to the user or to another app.
        if (!isValidBookId(toStd(name)) || known.contains(name)) {
            continue;
        }
        if (ImportJob::removeTree(root + "/" + name)) {
            ++removed;
        }
    }
    return removed;
}

} // namespace

StartupRecovery::StartupRecovery(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

RecoverySummary StartupRecovery::run(const QAtomicInt *cancel)
{
    RecoverySummary summary;
    BookRepository books(m_connection);
    JobRepository jobs(m_connection);
    QString error;

    QList<BookRef> refs;
    if (!books.listBookRefs(kMaxBooksAtStart, &refs, &error)) {
        summary.ok = false;
        summary.detail = "book list: " + error;
        return summary;
    }
    QSet<QString> known;
    QHash<QString, BookRef> byId;
    for (int i = 0; i < refs.size(); ++i) {
        known.insert(refs.at(i).id);
        byId.insert(refs.at(i).id, refs.at(i));
    }

    // 1. Interrupted jobs. The attempt count of the books row decides (authoritative).
    QList<JobRow> rows;
    if (!jobs.listJobs(static_cast<int>(kMaxQueueJobs), &rows, &error)) {
        summary.ok = false;
        summary.detail = "job list: " + error;
        return summary;
    }
    std::vector<JobRecord> records;
    for (int i = 0; i < rows.size(); ++i) {
        const JobRow &row = rows.at(i);
        const QHash<QString, BookRef>::const_iterator book = byId.constFind(row.bookId);
        if (book == byId.constEnd()) {
            continue;   // cannot happen with foreign keys; the row is deleted with its book
        }
        JobRecord record;
        record.jobId = static_cast<unsigned long>(row.jobId);
        record.bookId = toStd(row.bookId);
        record.state = row.state;
        record.enqueueSeq = static_cast<unsigned long>(row.enqueueSeq);
        record.attemptCount = book.value().attemptCount;
        record.errorCode = toStd(row.errorCode);
        record.token = JobToken(record.jobId, 1);
        records.push_back(record);
    }
    std::vector<std::string> stagingNames;
    const QStringList stagingEntries = namesIn(m_paths.bbifStagingRoot());
    for (int i = 0; i < stagingEntries.size(); ++i) {
        stagingNames.push_back(toStd(stagingEntries.at(i)));
    }
    const RecoveryPlan plan = planQueueRecovery(records, stagingNames);
    for (std::size_t i = 0; i < plan.jobs.size() && !stopped(cancel); ++i) {
        const RecoveryAction &action = plan.jobs[i];
        if (action.kind == kRecoveryKeep) {
            // Keep the mirror equal to the authoritative count (one statement, no state change).
            const QString bookId = QString::fromStdString(action.bookId);
            for (int r = 0; r < rows.size(); ++r) {
                if (rows.at(r).bookId == bookId && rows.at(r).attemptCount != action.newAttemptCount) {
                    jobs.updateJob(rows.at(r).jobId, rows.at(r).state, rows.at(r).stage,
                                   action.newAttemptCount, rows.at(r).errorCode,
                                   rows.at(r).generation, 0);
                }
            }
            continue;
        }
        if (!applyJobAction(m_connection, action, &error)) {
            qWarning() << "[recovery] cannot recover a job:" << error;
            summary.ok = false;
            summary.detail = error;
            continue;
        }
        if (action.kind == kRecoveryFail) {
            ++summary.jobsFailed;
        } else {
            ++summary.jobsRequeued;
        }
    }

    // 2. Queued books without a job row get one.
    QStringList withoutJob;
    if (jobs.listBooksWithoutJob(kMaxBooksAtStart, &withoutJob, &error)) {
        BbifIntegrity integrity(m_paths, m_connection);
        for (int i = 0; i < withoutJob.size() && !stopped(cancel); ++i) {
            if (integrity.queueRebuild(withoutJob.at(i), QString(), &error)) {
                ++summary.jobsCreated;
            }
        }
    }

    // 3. Staging that belongs to no live job (every name that does not parse is an orphan; the
    //    builder's folder is named after the book, so after a restart all of them are orphans).
    for (std::size_t i = 0; i < plan.stagingToRemove.size() && !stopped(cancel); ++i) {
        if (ImportJob::removeTree(m_paths.bbifStagingRoot() + "/" +
                                  QString::fromStdString(plan.stagingToRemove[i]))) {
            ++summary.stagingRemoved;
        }
    }

    // 4 and 5. Active generations and the sweep. Skipped when the shared documents folder is not
    // there at all (storage not mounted): that is not "every book lost its BBIF".
    if (!QFileInfo(m_paths.sharedRoot()).isDir()) {
        qWarning() << "[recovery] the shared documents folder is not available: generation checks skipped";
        return summary;
    }
    BbifIntegrity integrity(m_paths, m_connection);
    const std::set<std::string> noLiveGenerations;
    for (int i = 0; i < refs.size() && !stopped(cancel); ++i) {
        const BookRef &ref = refs.at(i);
        if (ref.state == kBookReady) {
            const bool hasGeneration = ref.nativeFormatVersion == static_cast<int>(kBbifVersion) &&
                                       !ref.activeGeneration.isEmpty();
            const QString generationDir = hasGeneration
                ? m_paths.optimizedGenerationDirectory(ref.id, ref.activeGeneration) : QString();
            if (generationDir.isEmpty() || !QFileInfo(generationDir + "/manifest.json").isFile()) {
                // READY must always mean "a valid generation exists"; also catches the books of
                // an older layout, whose BBIF was not in the shared folder.
                if (integrity.queueRebuild(ref.id, QString::fromLatin1("bbif_missing"), &error)) {
                    ++summary.readyRequeued;
                }
                continue;
            }
        }
        // Not open (nothing is open at startup); refuses to remove when the active generation is
        // set but missing, so a damaged book never loses its other generation here.
        summary.generationsRemoved += sweepBookGenerations(m_paths, ref.id, ref.activeGeneration,
                                                           noLiveGenerations, false);
    }
    // The orphan rule is "no row in `refs`". When the list hit its limit the snapshot is incomplete,
    // and a book beyond it would lose its folders (data loss): skip the sweep then.
    const bool snapshotComplete = refs.size() < kMaxBooksAtStart;
    if (!snapshotComplete) {
        qWarning() << "[recovery] the book list reached its limit: the orphan folder sweep is skipped";
    }
    if (!stopped(cancel) && snapshotComplete) {
        summary.orphanFoldersRemoved += removeOrphanBookFolders(m_paths.bbifRoot(), known);
        summary.orphanFoldersRemoved += removeOrphanBookFolders(m_paths.libraryDirectory(), known);
        summary.orphanFoldersRemoved += removeOrphanBookFolders(m_paths.coversRoot(), known);
    }
    qDebug() << "[recovery] requeued" << summary.jobsRequeued << "failed" << summary.jobsFailed
             << "jobs created" << summary.jobsCreated << "staging removed" << summary.stagingRemoved
             << "generations removed" << summary.generationsRemoved << "orphan folders"
             << summary.orphanFoldersRemoved << "ready requeued" << summary.readyRequeued;
    return summary;
}

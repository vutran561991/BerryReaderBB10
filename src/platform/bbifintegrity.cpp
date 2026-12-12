#include "bbifintegrity.h"

#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include "core/bookstate.h"
#include "jobrepository.h"

using namespace berryreader::core;

namespace {

BbifDigests toCoreDigests(const BookDigests &stored)
{
    BbifDigests digests;
    digests.manifest = stored.manifest.toStdString();
    digests.index = stored.index.toStdString();
    digests.styles = stored.styles.toStdString();
    digests.toc = stored.toc.toStdString();
    return digests;
}

} // namespace

BbifIntegrity::BbifIntegrity(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

BbifIntegrityResult BbifIntegrity::check(const QString &bookId, bool full)
{
    BbifIntegrityResult result;
    BookRepository books(m_connection);
    BookRecord book;
    bool found = false;
    QString error;
    if (!books.findById(bookId, &found, &book, &error) || !found) {
        result.detail = found ? "book lookup: " + error : "no such book";
        return result;
    }
    if (book.activeGeneration.isEmpty()) {
        result.verdict = kIntegrityNoGeneration;
        return result;
    }
    BookDigests stored;
    if (!books.findDigests(bookId, &found, &stored, &error) || !found) {
        result.detail = "digest lookup: " + error;
        return result;
    }
    result.audit = BbifFolderAudit(m_paths).audit(bookId, book.activeGeneration,
                                                  toCoreDigests(stored),
                                                  full ? kBbifAuditFull : kBbifAuditQuick);
    if (result.audit.ok()) {
        result.verdict = kIntegrityTrusted;
        return result;
    }
    // A cancelled audit proves nothing about the folder: report it as an error, queue nothing.
    if (result.audit.error == kBbifUnreadable && result.audit.detail == QLatin1String("cancelled")) {
        result.detail = "audit cancelled";
        return result;
    }
    result.verdict = kIntegrityCorrupt;
    result.detail = QString("%1 (%2)").arg(QLatin1String(bbifErrorName(result.audit.error)),
                                           result.audit.which);
    result.queued = queueRebuild(bookId,
                                 QString("bbif_") + QLatin1String(bbifErrorName(result.audit.error)),
                                 &error);
    if (!result.queued) {
        result.detail += "; not queued: " + error;
    }
    return result;
}

bool BbifIntegrity::queueRebuild(const QString &bookId, const QString &errorCode, QString *errorOut,
                                 bool resetAttempts)
{
    QString scratch;
    QString *error = errorOut ? errorOut : &scratch;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction()) {
        *error = "cannot start a transaction: " + db.lastError().text();
        return false;
    }
    BookRepository books(m_connection);
    JobRepository jobs(m_connection);
    bool found = false;
    JobRow job;
    bool ok = books.updateState(bookId, kBookQueued, errorCode, 0, error) &&
              jobs.findByBook(bookId, &found, &job, error);
    if (ok) {
        const qint64 seq = jobs.nextEnqueueSeq(error);
        ok = seq > 0;
        if (ok && found) {
            // A job that already waits keeps its place; any other job goes to the back of the line.
            if (job.state != kBookQueued) {
                ok = jobs.updateEnqueueSeq(job.jobId, seq, error);
            }
            ok = ok && jobs.updateJob(job.jobId, kBookQueued, QString(),
                                      resetAttempts ? 0 : job.attemptCount, QString(), QString(),
                                      error);
        } else if (ok) {
            JobRow row;
            row.bookId = bookId;
            row.state = kBookQueued;
            row.enqueueSeq = seq;
            ok = jobs.insertJob(row, 0, error);
        }
    }
    if (ok && resetAttempts) {
        ok = books.updateAttempts(bookId, 0, QString(), error);
    }
    if (ok && !db.commit()) {
        *error = "commit failed: " + db.lastError().text();
        ok = false;
    }
    if (!ok) {
        db.rollback();
    }
    return ok;
}

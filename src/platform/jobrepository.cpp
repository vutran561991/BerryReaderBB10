#include "jobrepository.h"

#include <QtCore/QDateTime>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "sqltext.h"

using berryreader::core::BookState;
using berryreader::core::bookStateName;
using berryreader::core::parseBookState;

namespace {

const char *const kColumns =
    "job_id, book_id, state, stage, enqueue_seq, attempt_count, error_code, generation,"
    " source_sha256, created_at, updated_at";

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

qint64 nowSeconds()
{
    return qint64(QDateTime::currentDateTime().toTime_t());
}

JobRow readRow(const QSqlQuery &query)
{
    JobRow row;
    row.jobId = query.value(0).toLongLong();
    row.bookId = query.value(1).toString();
    row.state = parseBookState(query.value(2).toString().toStdString(), 0);
    row.stage = query.value(3).toString();
    row.enqueueSeq = query.value(4).toLongLong();
    row.attemptCount = query.value(5).toInt();
    row.errorCode = query.value(6).toString();
    row.generation = query.value(7).toString();
    row.sourceSha256 = query.value(8).toString();
    row.createdAt = query.value(9).toLongLong();
    row.updatedAt = query.value(10).toLongLong();
    return row;
}

} // namespace

JobRepository::JobRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool JobRepository::insertJob(const JobRow &row, qint64 *jobId, QString *error)
{
    if (row.bookId.isEmpty()) {
        setError(error, "job book id is required");
        return false;
    }
    const qint64 now = nowSeconds();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("INSERT INTO processing_jobs (book_id, state, stage, enqueue_seq, attempt_count,"
                  " error_code, generation, source_sha256, created_at, updated_at)"
                  " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(sqlText(row.bookId));
    query.addBindValue(sqlText(QString::fromLatin1(bookStateName(row.state))));
    query.addBindValue(sqlText(row.stage));
    query.addBindValue(row.enqueueSeq);
    query.addBindValue(qMax(0, row.attemptCount));
    query.addBindValue(sqlText(row.errorCode));
    query.addBindValue(sqlText(row.generation));
    query.addBindValue(sqlText(row.sourceSha256));
    query.addBindValue(row.createdAt > 0 ? row.createdAt : now);
    query.addBindValue(row.updatedAt > 0 ? row.updatedAt : now);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (jobId) {
        *jobId = query.lastInsertId().toLongLong();
    }
    return true;
}

bool JobRepository::findByBook(const QString &bookId, bool *found, JobRow *row, QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QString("SELECT %1 FROM processing_jobs WHERE book_id = ?")
                      .arg(QLatin1String(kColumns)));
    query.addBindValue(sqlText(bookId));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        *row = readRow(query);
        *found = true;
    }
    return true;
}

bool JobRepository::listJobs(int limit, QList<JobRow> *rows, QString *error)
{
    rows->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QString("SELECT %1 FROM processing_jobs ORDER BY enqueue_seq, job_id LIMIT ?")
                      .arg(QLatin1String(kColumns)));
    query.addBindValue(qMax(0, limit));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        rows->append(readRow(query));
    }
    return true;
}

bool JobRepository::nextQueued(qint64 afterSeq, qint64 afterJobId, bool *found, JobRow *row,
                               QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    // The (state, enqueue_seq, job_id) index serves this query.
    query.prepare(QString("SELECT %1 FROM processing_jobs WHERE state = 'QUEUED'"
                          " AND (enqueue_seq > ? OR (enqueue_seq = ? AND job_id > ?))"
                          " ORDER BY enqueue_seq, job_id LIMIT 1").arg(QLatin1String(kColumns)));
    query.addBindValue(afterSeq);
    query.addBindValue(afterSeq);
    query.addBindValue(afterJobId);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        *row = readRow(query);
        *found = true;
    }
    return true;
}

bool JobRepository::updateEnqueueSeq(qint64 jobId, qint64 enqueueSeq, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE processing_jobs SET enqueue_seq = ?, updated_at = ? WHERE job_id = ?");
    query.addBindValue(enqueueSeq);
    query.addBindValue(nowSeconds());
    query.addBindValue(jobId);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, QString("no such job: %1").arg(jobId));
        return false;
    }
    return true;
}

bool JobRepository::listBooksWithoutJob(int limit, QStringList *bookIds, QString *error)
{
    bookIds->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT id FROM books WHERE state IN ('QUEUED', 'PROCESSING', 'PAUSED')"
                  " AND NOT EXISTS (SELECT 1 FROM processing_jobs j WHERE j.book_id = books.id)"
                  " ORDER BY added_at, id LIMIT ?");
    query.addBindValue(qMax(0, limit));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        bookIds->append(query.value(0).toString());
    }
    return true;
}

bool JobRepository::updateJob(qint64 jobId, BookState state, const QString &stage, int attemptCount,
                              const QString &errorCode, const QString &generation, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE processing_jobs SET state = ?, stage = ?, attempt_count = ?,"
                  " error_code = ?, generation = ?, updated_at = ? WHERE job_id = ?");
    query.addBindValue(sqlText(QString::fromLatin1(bookStateName(state))));
    query.addBindValue(sqlText(stage));
    query.addBindValue(qMax(0, attemptCount));
    query.addBindValue(sqlText(errorCode));
    query.addBindValue(sqlText(generation));
    query.addBindValue(nowSeconds());
    query.addBindValue(jobId);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, QString("no such job: %1").arg(jobId));
        return false;
    }
    return true;
}

bool JobRepository::deleteByBook(const QString &bookId, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("DELETE FROM processing_jobs WHERE book_id = ?");
    query.addBindValue(sqlText(bookId));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

int JobRepository::countByState(BookState state, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT count(*) FROM processing_jobs WHERE state = ?");
    query.addBindValue(sqlText(QString::fromLatin1(bookStateName(state))));
    if (!query.exec() || !query.next()) {
        setError(error, query.lastError().text());
        return -1;
    }
    return query.value(0).toInt();
}

qint64 JobRepository::nextEnqueueSeq(QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    if (!query.exec("SELECT COALESCE(MAX(enqueue_seq), 0) + 1 FROM processing_jobs") ||
        !query.next()) {
        setError(error, query.lastError().text());
        return 0;
    }
    return query.value(0).toLongLong();
}

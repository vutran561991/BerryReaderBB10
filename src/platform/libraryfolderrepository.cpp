#include "libraryfolderrepository.h"

#include <QtCore/QDateTime>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "sqltext.h"

namespace {

const char *const kSourceColumns =
    "source_id, book_id, kind, folder_id, path, size, mtime, sha256, volume_kind, last_seen_at";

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

QSqlQuery newQuery(const QString &connection)
{
    return QSqlQuery(QSqlDatabase::database(connection, false));
}

/** A folder id for binding: SQL NULL for -1 (a single-file source has no folder). */
QVariant folderIdValue(qint64 folderId)
{
    return folderId < 0 ? QVariant(QVariant::LongLong) : QVariant(folderId);
}

BookSourceRecord readSource(const QSqlQuery &query)
{
    BookSourceRecord row;
    row.sourceId = query.value(0).toLongLong();
    row.bookId = query.value(1).toString();
    row.kind = query.value(2).toString();
    row.folderId = query.value(3).isNull() ? -1 : query.value(3).toLongLong();
    row.path = query.value(4).toString();
    row.size = query.value(5).toLongLong();
    row.mtime = query.value(6).toLongLong();
    row.sha256 = query.value(7).toString();
    row.volumeKind = query.value(8).toString();
    row.lastSeenAt = query.value(9).toLongLong();
    return row;
}

bool readSources(QSqlQuery *query, QList<BookSourceRecord> *rows, QString *error)
{
    rows->clear();
    if (!query->exec()) {
        setError(error, query->lastError().text());
        return false;
    }
    while (query->next()) {
        rows->append(readSource(*query));
    }
    return true;
}

/** Runs a prepared UPDATE or DELETE and checks that exactly one row changed. */
bool execOne(QSqlQuery *query, const char *what, QString *error)
{
    if (!query->exec()) {
        setError(error, query->lastError().text());
        return false;
    }
    if (query->numRowsAffected() != 1) {
        setError(error, QString::fromLatin1(what));
        return false;
    }
    return true;
}

} // namespace

LibraryFolderRepository::LibraryFolderRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool LibraryFolderRepository::insertFolder(const LibraryFolderRecord &record, qint64 *folderId,
                                           QString *error)
{
    if (record.path.isEmpty()) {
        setError(error, "folder path is required");
        return false;
    }
    QSqlQuery query = newQuery(m_connection);
    query.prepare("INSERT INTO library_folders (path, volume_label, volume_kind, added_at,"
                  " last_scan_at, state) VALUES (?, ?, ?, ?, ?, ?)");
    query.addBindValue(sqlText(record.path));
    query.addBindValue(sqlText(record.volumeLabel));
    query.addBindValue(sqlText(record.volumeKind.isEmpty() ? QString::fromLatin1("internal")
                                                           : record.volumeKind));
    query.addBindValue(record.addedAt > 0 ? record.addedAt : nowSeconds());
    query.addBindValue(record.lastScanAt);
    query.addBindValue(sqlText(record.state.isEmpty() ? QString::fromLatin1("ACTIVE")
                                                      : record.state));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (folderId) {
        *folderId = query.lastInsertId().toLongLong();
    }
    return true;
}

bool LibraryFolderRepository::listFolders(QList<LibraryFolderRecord> *rows, QString *error)
{
    rows->clear();
    QSqlQuery query = newQuery(m_connection);
    if (!query.exec("SELECT folder_id, path, volume_label, volume_kind, added_at, last_scan_at, state"
                    " FROM library_folders ORDER BY folder_id")) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        LibraryFolderRecord row;
        row.folderId = query.value(0).toLongLong();
        row.path = query.value(1).toString();
        row.volumeLabel = query.value(2).toString();
        row.volumeKind = query.value(3).toString();
        row.addedAt = query.value(4).toLongLong();
        row.lastScanAt = query.value(5).toLongLong();
        row.state = query.value(6).toString();
        rows->append(row);
    }
    return true;
}

int LibraryFolderRepository::countFolders(QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    if (!query.exec("SELECT count(*) FROM library_folders") || !query.next()) {
        setError(error, query.lastError().text());
        return -1;
    }
    return query.value(0).toInt();
}

bool LibraryFolderRepository::setLastScan(qint64 folderId, qint64 scanAt, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare("UPDATE library_folders SET last_scan_at = ? WHERE folder_id = ?");
    query.addBindValue(scanAt);
    query.addBindValue(folderId);
    return execOne(&query, "no such folder", error);
}

bool LibraryFolderRepository::deleteFolder(qint64 folderId, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare("DELETE FROM library_folders WHERE folder_id = ?");
    query.addBindValue(folderId);
    return execOne(&query, "no such folder", error);
}

bool LibraryFolderRepository::insertSource(const BookSourceRecord &record, qint64 *sourceId,
                                           QString *error)
{
    if (record.bookId.isEmpty() || record.path.isEmpty()) {
        setError(error, "source book id and path are required");
        return false;
    }
    if ((record.kind != QLatin1String("folder") && record.kind != QLatin1String("file")) ||
        (record.kind == QLatin1String("folder")) != (record.folderId >= 0)) {
        setError(error, "source kind and folder id do not match");
        return false;
    }
    QSqlQuery query = newQuery(m_connection);
    query.prepare("INSERT INTO book_sources (book_id, kind, folder_id, path, size, mtime, sha256,"
                  " volume_kind, last_seen_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(sqlText(record.bookId));
    query.addBindValue(sqlText(record.kind));
    query.addBindValue(folderIdValue(record.folderId));
    query.addBindValue(sqlText(record.path));
    query.addBindValue(record.size);
    query.addBindValue(record.mtime);
    query.addBindValue(sqlText(record.sha256));
    query.addBindValue(sqlText(record.volumeKind.isEmpty() ? QString::fromLatin1("internal")
                                                           : record.volumeKind));
    query.addBindValue(record.lastSeenAt > 0 ? record.lastSeenAt : nowSeconds());
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (sourceId) {
        *sourceId = query.lastInsertId().toLongLong();
    }
    return true;
}

bool LibraryFolderRepository::listSourcesForBook(const QString &bookId,
                                                 QList<BookSourceRecord> *rows, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare(QString("SELECT %1 FROM book_sources WHERE book_id = ? ORDER BY source_id")
                      .arg(QLatin1String(kSourceColumns)));
    query.addBindValue(sqlText(bookId));
    return readSources(&query, rows, error);
}

bool LibraryFolderRepository::listSourcesForFolder(qint64 folderId, qint64 afterSourceId, int limit,
                                                   QList<BookSourceRecord> *rows, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare(QString("SELECT %1 FROM book_sources WHERE folder_id = ? AND source_id > ?"
                          " ORDER BY source_id LIMIT ?").arg(QLatin1String(kSourceColumns)));
    query.addBindValue(folderId);
    query.addBindValue(afterSourceId);
    query.addBindValue(qMax(0, limit));
    return readSources(&query, rows, error);
}

bool LibraryFolderRepository::listFileSources(qint64 afterSourceId, int limit,
                                              QList<BookSourceRecord> *rows, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare(QString("SELECT %1 FROM book_sources WHERE folder_id IS NULL AND source_id > ?"
                          " ORDER BY source_id LIMIT ?").arg(QLatin1String(kSourceColumns)));
    query.addBindValue(afterSourceId);
    query.addBindValue(qMax(0, limit));
    return readSources(&query, rows, error);
}

bool LibraryFolderRepository::findSourceByPath(qint64 folderId, const QString &path, bool *found,
                                               BookSourceRecord *row, QString *error)
{
    *found = false;
    QSqlQuery query = newQuery(m_connection);
    // `folder_id IS ?` is true for NULL = NULL (a single-file source) and for equal ids.
    query.prepare(QString("SELECT %1 FROM book_sources WHERE folder_id IS ? AND path = ?"
                          " ORDER BY source_id LIMIT 1").arg(QLatin1String(kSourceColumns)));
    query.addBindValue(folderIdValue(folderId));
    query.addBindValue(sqlText(path));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        *row = readSource(query);
        *found = true;
    }
    return true;
}

bool LibraryFolderRepository::listSourcesBySha256(const QString &sha256,
                                                  QList<BookSourceRecord> *rows, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare(QString("SELECT %1 FROM book_sources WHERE sha256 = ? ORDER BY source_id")
                      .arg(QLatin1String(kSourceColumns)));
    query.addBindValue(sqlText(sha256));
    return readSources(&query, rows, error);
}

bool LibraryFolderRepository::updateSourceScan(qint64 sourceId, qint64 size, qint64 mtime,
                                               const QString &sha256, qint64 lastSeenAt,
                                               QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare("UPDATE book_sources SET size = ?, mtime = ?, sha256 = ?, last_seen_at = ?"
                  " WHERE source_id = ?");
    query.addBindValue(size);
    query.addBindValue(mtime);
    query.addBindValue(sqlText(sha256));
    query.addBindValue(lastSeenAt);
    query.addBindValue(sourceId);
    return execOne(&query, "no such source", error);
}

bool LibraryFolderRepository::updateSourcePath(qint64 sourceId, qint64 folderId, const QString &path,
                                               QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare("UPDATE book_sources SET folder_id = ?, path = ?,"
                  " kind = CASE WHEN ? IS NULL THEN 'file' ELSE 'folder' END WHERE source_id = ?");
    query.addBindValue(folderIdValue(folderId));
    query.addBindValue(sqlText(path));
    query.addBindValue(folderIdValue(folderId));
    query.addBindValue(sourceId);
    return execOne(&query, "no such source", error);
}

bool LibraryFolderRepository::deleteSource(qint64 sourceId, QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    query.prepare("DELETE FROM book_sources WHERE source_id = ?");
    query.addBindValue(sourceId);
    return execOne(&query, "no such source", error);
}

int LibraryFolderRepository::countSources(QString *error)
{
    QSqlQuery query = newQuery(m_connection);
    if (!query.exec("SELECT count(*) FROM book_sources") || !query.next()) {
        setError(error, query.lastError().text());
        return -1;
    }
    return query.value(0).toInt();
}

bool LibraryFolderRepository::booksOnlyInFolder(qint64 folderId, QStringList *bookIds,
                                                QString *error)
{
    bookIds->clear();
    QSqlQuery query = newQuery(m_connection);
    query.prepare("SELECT DISTINCT book_id FROM book_sources WHERE folder_id = ?"
                  " AND book_id NOT IN (SELECT book_id FROM book_sources"
                  "                     WHERE folder_id IS NULL OR folder_id <> ?)");
    query.addBindValue(folderId);
    query.addBindValue(folderId);
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        bookIds->append(query.value(0).toString());
    }
    return true;
}

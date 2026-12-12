#include "bookrepository.h"

#include <QtCore/QDateTime>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "sqltext.h"

using berryreader::core::BookState;
using berryreader::core::bookStateName;
using berryreader::core::parseBookState;

namespace {

QString nameOf(BookState state)
{
    return QString::fromLatin1(bookStateName(state));
}

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

} // namespace

BookRepository::BookRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

QString BookRepository::newBookId()
{
    QString text = QUuid::createUuid().toString(); // "{xxxxxxxx-...}"
    text.remove('{');
    text.remove('}');
    return text;
}

bool BookRepository::insertBook(const BookRecord &record, QString *error)
{
    if (record.id.isEmpty() || record.sha256.isEmpty()) {
        setError(error, "book id and sha256 are required");
        return false;
    }
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(
        "INSERT INTO books (id, format, title, author, sha256, file_size, original_name,"
        " state, state_error, processing_progress, content_format_version, added_at)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(sqlText(record.id));
    query.addBindValue(sqlText(record.format));
    query.addBindValue(sqlText(record.title));
    query.addBindValue(sqlText(record.author));
    query.addBindValue(sqlText(record.sha256));
    query.addBindValue(record.fileSize);
    query.addBindValue(sqlText(record.originalName));
    query.addBindValue(sqlText(nameOf(record.state)));
    query.addBindValue(sqlText(record.stateError));
    query.addBindValue(qBound(0, record.processingProgress, 100));
    query.addBindValue(record.contentFormatVersion);
    query.addBindValue(record.addedAt > 0 ? record.addedAt
                                          : qint64(QDateTime::currentDateTime().toTime_t()));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

bool BookRepository::findBySha256(const QString &sha256, bool *found, BookRecord *record,
                                  QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(
        "SELECT id, format, title, author, sha256, file_size, original_name, state,"
        " state_error, processing_progress, content_format_version, native_format_version,"
        " active_generation, added_at"
        " FROM books WHERE sha256 = ?"
        " ORDER BY (state = 'FAILED'), added_at LIMIT 1");
    query.addBindValue(sqlText(sha256));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (!query.next()) {
        return true;
    }
    record->id = query.value(0).toString();
    record->format = query.value(1).toString();
    record->title = query.value(2).toString();
    record->author = query.value(3).toString();
    record->sha256 = query.value(4).toString();
    record->fileSize = query.value(5).toLongLong();
    record->originalName = query.value(6).toString();
    record->state = parseBookState(query.value(7).toString().toStdString(), 0);
    record->stateError = query.value(8).toString();
    record->processingProgress = query.value(9).toInt();
    record->contentFormatVersion = query.value(10).toInt();
    record->nativeFormatVersion = query.value(11).toInt();
    record->activeGeneration = query.value(12).toString();
    record->addedAt = query.value(13).toLongLong();
    *found = true;
    return true;
}

bool BookRepository::findById(const QString &id, bool *found, BookRecord *record, QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(
        "SELECT id, format, title, author, isbn, language, sha256, file_size, original_name, state,"
        " state_error, processing_progress, content_format_version, native_format_version,"
        " active_generation, cover_source, metadata_locked_fields, added_at"
        " FROM books WHERE id = ?");
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (!query.next()) {
        return true;
    }
    record->id = query.value(0).toString();
    record->format = query.value(1).toString();
    record->title = query.value(2).toString();
    record->author = query.value(3).toString();
    record->isbn = query.value(4).toString();
    record->language = query.value(5).toString();
    record->sha256 = query.value(6).toString();
    record->fileSize = query.value(7).toLongLong();
    record->originalName = query.value(8).toString();
    record->state = parseBookState(query.value(9).toString().toStdString(), 0);
    record->stateError = query.value(10).toString();
    record->processingProgress = query.value(11).toInt();
    record->contentFormatVersion = query.value(12).toInt();
    record->nativeFormatVersion = query.value(13).toInt();
    record->activeGeneration = query.value(14).toString();
    record->coverSource = query.value(15).toString();
    record->metadataLockedFields = query.value(16).toString();
    record->addedAt = query.value(17).toLongLong();
    *found = true;
    return true;
}

bool BookRepository::updateState(const QString &id, BookState state, const QString &stateError,
                                 int progress, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET state = ?, state_error = ?, processing_progress = ?"
                  " WHERE id = ?");
    query.addBindValue(sqlText(nameOf(state)));
    query.addBindValue(sqlText(stateError));
    query.addBindValue(qBound(0, progress, 100));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

bool BookRepository::deleteBook(const QString &id, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("DELETE FROM books WHERE id = ?");
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

namespace {

/** One UPDATE of the four fields, the lock list and the metadata state/source (allowed in every state). */
bool updateDetails(const QString &connection, const QString &id, const QString &title,
                   const QString &author, const QString &isbn, const QString &language,
                   const QString &lockedFields, const char *metadataState,
                   const char *metadataSource, QString *error)
{
    // Editing is allowed while the book is QUEUED or PROCESSING. The queue's
    // activation transaction writes only content columns, never these, so an edit survives it.
    QSqlQuery query(QSqlDatabase::database(connection, false));
    query.prepare("UPDATE books SET title = ?, author = ?, isbn = ?, language = ?,"
                  " metadata_locked_fields = ?, metadata_state = ?, metadata_source = ?"
                  " WHERE id = ?");
    query.addBindValue(sqlText(title));
    query.addBindValue(sqlText(author));
    query.addBindValue(sqlText(isbn));
    query.addBindValue(sqlText(language));
    query.addBindValue(sqlText(lockedFields));
    query.addBindValue(sqlText(QString::fromLatin1(metadataState)));
    query.addBindValue(sqlText(QString::fromLatin1(metadataSource)));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

} // namespace

bool BookRepository::updateEditedDetails(const QString &id, const QString &title,
                                         const QString &author, const QString &isbn,
                                         const QString &language, const QString &lockedFields,
                                         QString *error)
{
    return updateDetails(m_connection, id, title, author, isbn, language, lockedFields, "EDITED",
                         "user", error);
}

bool BookRepository::updateFetchedDetails(const QString &id, const QString &title,
                                          const QString &author, const QString &isbn,
                                          const QString &language, const QString &lockedFields,
                                          QString *error)
{
    return updateDetails(m_connection, id, title, author, isbn, language, lockedFields, "FETCHED",
                         "openlibrary", error);
}

bool BookRepository::updateCoverSource(const QString &id, const QString &coverSource,
                                       QString *error)
{
    // Same rule as updateEditedDetails: allowed in every state.
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET cover_source = ? WHERE id = ?");
    query.addBindValue(sqlText(coverSource));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

bool BookRepository::updateNativeGeneration(const QString &id, int nativeFormatVersion,
                                            const QString &activeGeneration, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET native_format_version = ?, active_generation = ?"
                  " WHERE id = ?");
    query.addBindValue(nativeFormatVersion);
    query.addBindValue(sqlText(activeGeneration));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

bool BookRepository::updateDigests(const QString &id, const BookDigests &digests, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET manifest_sha256 = ?, index_sha256 = ?, styles_sha256 = ?,"
                  " toc_sha256 = ? WHERE id = ?");
    query.addBindValue(sqlText(digests.manifest));
    query.addBindValue(sqlText(digests.index));
    query.addBindValue(sqlText(digests.styles));
    query.addBindValue(sqlText(digests.toc));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

bool BookRepository::findDigests(const QString &id, bool *found, BookDigests *digests,
                                 QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT manifest_sha256, index_sha256, styles_sha256, toc_sha256"
                  " FROM books WHERE id = ?");
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        digests->manifest = query.value(0).toString();
        digests->index = query.value(1).toString();
        digests->styles = query.value(2).toString();
        digests->toc = query.value(3).toString();
        *found = true;
    }
    return true;
}

bool BookRepository::updateAttempts(const QString &id, int attemptCount, const QString &errorCode,
                                    QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET attempt_count = ?, build_error_code = ? WHERE id = ?");
    query.addBindValue(qMax(0, attemptCount));
    query.addBindValue(sqlText(errorCode));
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + id);
        return false;
    }
    return true;
}

bool BookRepository::findAttempts(const QString &id, bool *found, int *attemptCount,
                                  QString *errorCode, QString *error)
{
    *found = false;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT attempt_count, build_error_code FROM books WHERE id = ?");
    query.addBindValue(sqlText(id));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        *attemptCount = query.value(0).toInt();
        *errorCode = query.value(1).toString();
        *found = true;
    }
    return true;
}

bool BookRepository::listBookRefs(int limit, QList<BookRef> *refs, QString *error)
{
    refs->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT id, state, native_format_version, active_generation, attempt_count"
                  " FROM books ORDER BY id LIMIT ?");
    query.addBindValue(qMax(0, limit));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        BookRef ref;
        ref.id = query.value(0).toString();
        ref.state = berryreader::core::parseBookState(query.value(1).toString().toStdString(), 0);
        ref.nativeFormatVersion = query.value(2).toInt();
        ref.activeGeneration = query.value(3).toString();
        ref.attemptCount = qMax(0, query.value(4).toInt());
        refs->append(ref);
    }
    return true;
}

int BookRepository::countBooks(QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    if (!query.exec("SELECT count(*) FROM books") || !query.next()) {
        setError(error, query.lastError().text());
        return -1;
    }
    return query.value(0).toInt();
}

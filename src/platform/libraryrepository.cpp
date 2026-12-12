#include "libraryrepository.h"

#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include <string>

#include "bookrepository.h"
#include "core/importpolicy.h"
#include "sqltext.h"

using namespace berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/** Fixed SQL text per sort (never built from user input). `b` is the books table alias. */
const char *orderBy(LibrarySort sort)
{
    switch (sort) {
    case kSortTitle:
        return " ORDER BY b.title COLLATE NOCASE ASC, b.added_at DESC, b.id";
    case kSortAdded:
        return " ORDER BY b.added_at DESC, b.id";
    case kSortRecent:
        break;
    }
    // Books never opened have last_opened_at 0 and so follow the opened ones.
    return " ORDER BY b.last_opened_at DESC, b.added_at DESC, b.id";
}

} // namespace

LibraryRepository::LibraryRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

namespace {

/**
 * The columns and joins shared by the list and the single-book read, so both compute the status
 * fields and the reading percentage with one formula. The percentage comes from the stored
 * position and the chapter character counts; the sums are per book and use the
 * (book_id, spine_index) primary key.
 */
const char *const kItemSelect =
    "SELECT b.id, b.format, b.title, b.author, b.state, b.state_error, b.last_opened_at,"
    " b.added_at, rs.book_id, rs.spine_index, rs.char_offset,"
    " (SELECT COALESCE(SUM(c.char_count), 0) FROM chapters c WHERE c.book_id = b.id),"
    " (SELECT COALESCE(SUM(c.char_count), 0) FROM chapters c"
    "   WHERE c.book_id = b.id AND c.spine_index < rs.spine_index),"
    " (SELECT COALESCE(MAX(c.char_count), 0) FROM chapters c"
    "   WHERE c.book_id = b.id AND c.spine_index = rs.spine_index),"
    " b.progress, rs.bbif_generation"
    " FROM books b LEFT JOIN reading_state rs ON rs.book_id = b.id";

/** Runs `sql` (kItemSelect plus a WHERE/ORDER part) with text `binds` and reads every row. */
bool readItems(const QString &connection, const QString &sql, const QStringList &binds,
               QList<LibraryItem> *items, QString *error)
{
    items->clear();
    QSqlQuery query(QSqlDatabase::database(connection, false));
    query.setForwardOnly(true);
    query.prepare(sql);
    for (int i = 0; i < binds.size(); ++i) {
        query.addBindValue(sqlText(binds.at(i)));
    }
    if (!query.exec()) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    while (query.next()) {
        LibraryItem item;
        item.id = query.value(0).toString();
        item.format = query.value(1).toString();
        item.title = query.value(2).toString();
        item.author = query.value(3).toString();
        item.state = query.value(4).toString();
        item.stateError = query.value(5).toString();
        item.lastOpenedAt = query.value(6).toLongLong();
        item.addedAt = query.value(7).toLongLong();
        if (!query.value(8).isNull()) {   // a reading position is stored
            // char_offset is in BBIF code points while chapters.char_count is the import-time
            // count, so the estimate can differ from the reader footer (OBS-5, device run
            // 2026-12-03): the percent the reader stored wins when there is one.
            const int estimated = readingPercent(query.value(11).toLongLong(),
                                                 query.value(12).toLongLong(),
                                                 query.value(13).toLongLong(),
                                                 query.value(10).toLongLong());
            item.progress = libraryReadingPercent(!query.value(15).toString().isEmpty(),
                                                  query.value(14).toInt(), estimated);
        }
        *items << item;
    }
    return true;
}

} // namespace

bool LibraryRepository::listBooks(LibrarySort sort, const QString &search,
                                  QList<LibraryItem> *items, QString *error) const
{
    const QString pattern = fromUtf8(searchLikePattern(utf8(search)));

    QString sql = QString::fromLatin1(kItemSelect);
    QStringList binds;
    if (!pattern.isEmpty()) {
        sql += " WHERE b.title LIKE ? ESCAPE '\\' OR b.author LIKE ? ESCAPE '\\'";
        binds << pattern << pattern;
    }
    sql += QString::fromLatin1(orderBy(sort));
    return readItems(m_connection, sql, binds, items, error);
}

bool LibraryRepository::findItem(const QString &bookId, bool *found, LibraryItem *item,
                                 QString *error) const
{
    *found = false;
    QList<LibraryItem> rows;
    const QString sql = QString::fromLatin1(kItemSelect) + " WHERE b.id = ?";
    if (!readItems(m_connection, sql, QStringList() << bookId, &rows, error)) {
        return false;
    }
    if (!rows.isEmpty()) {
        *found = true;
        *item = rows.first();
    }
    return true;
}

bool LibraryRepository::countStates(LibraryCounts *counts, QString *error) const
{
    *counts = LibraryCounts();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.setForwardOnly(true);
    if (!query.exec("SELECT state, COUNT(*) FROM books GROUP BY state")) {
        if (error) {
            *error = query.lastError().text();
        }
        return false;
    }
    while (query.next()) {
        addLibraryCount(counts, utf8(query.value(0).toString()), query.value(1).toInt());
    }
    return true;
}

bool LibraryRepository::deleteBookRow(const QString &bookId, QString *error)
{
    if (!isValidBookId(utf8(bookId))) {
        if (error) {
            *error = "not a book id";
        }
        return false;
    }
    return BookRepository(m_connection).deleteBook(bookId, error);
}

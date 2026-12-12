#include "bookmodelstore.h"

#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "core/bookstate.h"
#include "core/bbifrows.h"
#include "sqltext.h"

using namespace berryreader::core;

namespace {

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/** Runs `query` and, on failure, fills `error` and returns false. */
bool run(QSqlQuery *query, QString *error)
{
    if (query->exec()) {
        return true;
    }
    *error = query->lastError().text();
    return false;
}

bool deleteRows(const QSqlDatabase &db, const char *table, const QString &bookId, QString *error)
{
    QSqlQuery query(db);
    query.prepare(QString("DELETE FROM %1 WHERE book_id = ?").arg(QLatin1String(table)));
    query.addBindValue(sqlText(bookId));
    return run(&query, error);
}

} // namespace

BookModelStore::BookModelStore(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool BookModelStore::saveRegisteredMetadata(const QString &bookId, const BookModel &model,
                                            bool hasCover, QString *error)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QSqlQuery update(db);
    update.prepare("UPDATE books SET title = ?, author = ?, isbn = ?, language = ?, cover_source = ?"
                   " WHERE id = ?");
    update.addBindValue(sqlText(fromUtf8(model.metadata.title)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.author)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.isbn)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.language)));
    update.addBindValue(QString::fromLatin1(hasCover ? "embedded" : "none"));
    update.addBindValue(sqlText(bookId));
    if (!run(&update, error)) {
        return false;
    }
    if (update.numRowsAffected() != 1) {
        *error = "no such book: " + bookId;
        return false;
    }
    return true;
}

bool BookModelStore::saveResetMetadata(const QString &bookId, const BookModel &model, bool hasCover,
                                       QString *error)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    // The state, the generation, the chapters and the reading position are not touched: "reset" only
    // takes the book's own details back.
    QSqlQuery update(db);
    update.prepare("UPDATE books SET title = ?, author = ?, isbn = ?, language = ?, cover_source = ?,"
                   " metadata_locked_fields = '', metadata_state = 'NONE', metadata_source = ''"
                   " WHERE id = ?");
    update.addBindValue(sqlText(fromUtf8(model.metadata.title)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.author)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.isbn)));
    update.addBindValue(sqlText(fromUtf8(model.metadata.language)));
    update.addBindValue(QString::fromLatin1(hasCover ? "embedded" : "none"));
    update.addBindValue(sqlText(bookId));
    if (!run(&update, error)) {
        return false;
    }
    if (update.numRowsAffected() != 1) {
        *error = "no such book: " + bookId;
        return false;
    }
    return true;
}

bool BookModelStore::replaceChaptersAndToc(const QString &bookId,
                                           const std::vector<ChapterRowData> &chapters,
                                           const std::vector<TocRowData> &toc, QString *error)
{
    const QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!deleteRows(db, "chapters", bookId, error) || !deleteRows(db, "toc", bookId, error)) {
        return false;
    }
    QSqlQuery chapter(db);
    chapter.prepare("INSERT INTO chapters (book_id, spine_index, href, title, char_count)"
                    " VALUES (?, ?, ?, ?, ?)");
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        chapter.bindValue(0, sqlText(bookId));
        chapter.bindValue(1, chapters[i].spineIndex);
        chapter.bindValue(2, sqlText(fromUtf8(chapters[i].href)));
        chapter.bindValue(3, sqlText(fromUtf8(chapters[i].title)));
        chapter.bindValue(4, chapters[i].charCount);
        if (!run(&chapter, error)) {
            return false;
        }
    }
    QSqlQuery rows(db);
    rows.prepare("INSERT INTO toc (book_id, position, level, title, href) VALUES (?, ?, ?, ?, ?)");
    for (std::size_t i = 0; i < toc.size(); ++i) {
        rows.bindValue(0, sqlText(bookId));
        rows.bindValue(1, toc[i].position);
        rows.bindValue(2, toc[i].level);
        rows.bindValue(3, sqlText(fromUtf8(toc[i].title)));
        rows.bindValue(4, sqlText(fromUtf8(toc[i].href)));
        if (!run(&rows, error)) {
            return false;
        }
    }
    return true;
}

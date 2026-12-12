#include "bookmarkrepository.h"

#include <QtCore/QDateTime>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include <string>

#include "core/bbifformat.h"
#include "core/bookmarks.h"
#include "sqltext.h"

using namespace berryreader::core;

namespace {

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

} // namespace

BookmarkRepository::BookmarkRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool BookmarkRepository::list(const QString &bookId, QList<StoredBookmark> *bookmarks,
                              QString *error) const
{
    bookmarks->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    // The chapter is looked up by href: it survives a rebuild that changed the spine order
    // (the same rule as core::resolveChapterIndex).
    query.prepare("SELECT b.id, b.chapter_href, b.spine_index, b.char_offset, b.snippet,"
                  " b.content_version, b.created_at, c.spine_index, c.title,"
                  " b.bbif_generation, b.block_id, b.codepoint_offset, b.offset_unit"
                  " FROM bookmarks b LEFT JOIN chapters c"
                  "  ON c.book_id = b.book_id AND c.href = b.chapter_href"
                  " WHERE b.book_id = ?"
                  " ORDER BY COALESCE(c.spine_index, b.spine_index), b.char_offset, b.id"
                  " LIMIT ?");
    query.addBindValue(sqlText(bookId));
    query.addBindValue(static_cast<int>(kMaxBookmarksPerBook));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        StoredBookmark row;
        row.id = query.value(0).toInt();
        // makeAnchor bounds every field, so a damaged row cannot hand out oversized text.
        row.anchor = makeAnchor(utf8(query.value(1).toString()), query.value(2).toInt(),
                                query.value(3).toInt(), utf8(query.value(4).toString()),
                                utf8(query.value(5).toString()));
        row.createdAt = query.value(6).toLongLong();
        row.chapterIndex = query.value(7).isNull() ? row.anchor.spineIndex : query.value(7).toInt();
        row.chapterTitle = query.value(8).toString();
        const QString bbifGen = query.value(9).toString();
        if (!bbifGen.isEmpty()) {
            row.hasBbifAnchor = true;
            row.bbifAnchor = makeBbifAnchor(
                utf8(bbifGen), row.anchor.chapterHref, row.chapterIndex,
                static_cast<unsigned long>(query.value(10).toLongLong()),
                static_cast<unsigned long>(query.value(11).toLongLong()),
                row.anchor.snippet, row.anchor.contentVersion);
        }
        bookmarks->append(row);
    }
    return true;
}

bool BookmarkRepository::insert(const QString &bookId, const Anchor &anchor,
                                const QString &fontConfigKey, int *id, QString *error)
{
    return insert(bookId, anchor, fontConfigKey, id, error, 0);
}

bool BookmarkRepository::insert(const QString &bookId, const Anchor &anchor,
                                const QString &fontConfigKey, int *id, QString *error,
                                const BbifAnchor *bbifAnchor)
{
    const QString bbifGen = bbifAnchor ? fromUtf8(bbifAnchor->generation) : QString();
    const qint64 blkId = bbifAnchor ? static_cast<qint64>(bbifAnchor->blockId) : 0;
    const qint64 cpOff = bbifAnchor ? static_cast<qint64>(bbifAnchor->codepointOffset) : 0;
    const QString unit = QString::fromLatin1(kOffsetUnitCodepoint);

    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("INSERT INTO bookmarks (book_id, chapter_href, spine_index, char_offset,"
                  " snippet, content_version, font_config_key, label, created_at,"
                  " bbif_generation, block_id, codepoint_offset, offset_unit)"
                  " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(sqlText(bookId));
    query.addBindValue(sqlText(fromUtf8(anchor.chapterHref)));
    query.addBindValue(anchor.spineIndex);
    query.addBindValue(anchor.charOffset);
    query.addBindValue(sqlText(fromUtf8(anchor.snippet)));
    query.addBindValue(sqlText(fromUtf8(anchor.contentVersion)));
    query.addBindValue(sqlText(fontConfigKey));
    query.addBindValue(sqlText(QString()));  // label: bookmarks are not named
    query.addBindValue(qint64(QDateTime::currentDateTime().toTime_t()));
    query.addBindValue(sqlText(bbifGen));
    query.addBindValue(blkId);
    query.addBindValue(cpOff);
    query.addBindValue(sqlText(unit));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (id) {
        *id = query.lastInsertId().toInt();
    }
    return true;
}

bool BookmarkRepository::remove(const QString &bookId, int bookmarkId, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("DELETE FROM bookmarks WHERE id = ? AND book_id = ?");
    query.addBindValue(bookmarkId);
    query.addBindValue(sqlText(bookId));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, QString("no bookmark %1 in this book").arg(bookmarkId));
        return false;
    }
    return true;
}

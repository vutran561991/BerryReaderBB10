#include "readingrepository.h"

#include <QtCore/QDateTime>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "core/bbifformat.h"
#include "core/bookstate.h"
#include "core/importpolicy.h"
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

ReadingRepository::ReadingRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

ReadingError ReadingRepository::loadBook(const QString &bookId, ReadingBook *book,
                                         QString *error) const
{
    if (!isValidBookId(utf8(bookId))) {
        return kReadingNoSuchBook;
    }
    const QSqlDatabase db = QSqlDatabase::database(m_connection, false);

    QSqlQuery info(db);
    info.prepare("SELECT title, state, content_format_version, native_format_version,"
                 " active_generation FROM books WHERE id = ?");   // column 2 is not used any more
    info.addBindValue(sqlText(bookId));
    if (!info.exec()) {
        setError(error, info.lastError().text());
        return kReadingDatabase;
    }
    if (!info.next()) {
        return kReadingNoSuchBook;
    }
    // The state fields are filled before any refusal, so the caller can say WHY (queued, failed,
    // not built) without a second query. The reader opens only a READY book with an active BBIF
    // generation of the current format; the legacy content_format_version no longer counts.
    book->title = info.value(0).toString();
    book->state = parseBookState(utf8(info.value(1).toString()), 0);
    book->nativeFormatVersion = info.value(3).toInt();
    book->activeGeneration = info.value(4).toString();
    if (book->state != kBookReady || book->nativeFormatVersion != static_cast<int>(kBbifVersion) ||
        book->activeGeneration.isEmpty()) {
        return kReadingNotReady;
    }

    // spine_index is 0..n-1 without gaps (BookModelStore writes the whole spine), so the order
    // of the rows is the spine index.
    QSqlQuery chapters(db);
    chapters.prepare("SELECT href, char_count FROM chapters WHERE book_id = ? ORDER BY spine_index");
    chapters.addBindValue(sqlText(bookId));
    if (!chapters.exec()) {
        setError(error, chapters.lastError().text());
        return kReadingDatabase;
    }
    book->chapterHrefs.clear();
    book->chapterCharCounts.clear();
    while (chapters.next()) {
        book->chapterHrefs << chapters.value(0).toString();
        book->chapterCharCounts << chapters.value(1).toInt();
    }
    if (book->chapterHrefs.isEmpty()) {
        return kReadingNoChapters;
    }

    QSqlQuery state(db);
    state.prepare("SELECT chapter_href, spine_index, char_offset, snippet, content_version,"
                  " bbif_generation, block_id, codepoint_offset, offset_unit"
                  " FROM reading_state WHERE book_id = ?");
    state.addBindValue(sqlText(bookId));
    if (!state.exec()) {
        setError(error, state.lastError().text());
        return kReadingDatabase;
    }
    book->hasPosition = state.next();
    book->hasBbifPosition = false;
    if (book->hasPosition) {
        // makeAnchor bounds every field, so a damaged row cannot hand out oversized text.
        book->position = makeAnchor(utf8(state.value(0).toString()), state.value(1).toInt(),
                                    state.value(2).toInt(), utf8(state.value(3).toString()),
                                    utf8(state.value(4).toString()));
        const QString bbifGen = state.value(5).toString();
        if (!bbifGen.isEmpty()) {
            book->hasBbifPosition = true;
            book->bbifPosition = makeBbifAnchor(
                utf8(bbifGen), book->position.chapterHref, book->position.spineIndex,
                static_cast<unsigned long>(state.value(6).toLongLong()),
                static_cast<unsigned long>(state.value(7).toLongLong()),
                book->position.snippet, book->position.contentVersion);
        }
    }
    return kReadingOk;
}

bool ReadingRepository::saveReadingState(const QString &bookId, const Anchor &anchor,
                                         const QString &fontConfigKey, QString *error)
{
    return saveReadingState(bookId, anchor, fontConfigKey, error, 0);
}

bool ReadingRepository::saveReadingState(const QString &bookId, const Anchor &anchor,
                                         const QString &fontConfigKey, QString *error,
                                         const BbifAnchor *bbifAnchor)
{
    const QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    const qint64 now = QDateTime::currentDateTime().toTime_t();
    const QString bbifGen = bbifAnchor ? fromUtf8(bbifAnchor->generation) : QString();
    const qint64 blkId = bbifAnchor ? static_cast<qint64>(bbifAnchor->blockId) : 0;
    const qint64 cpOff = bbifAnchor ? static_cast<qint64>(bbifAnchor->codepointOffset) : 0;
    const QString unit = QString::fromLatin1(kOffsetUnitCodepoint);

    // UPDATE first, then INSERT when the book has no row yet.
    QSqlQuery update(db);
    update.prepare("UPDATE reading_state SET chapter_href = ?, spine_index = ?, char_offset = ?,"
                   " snippet = ?, content_version = ?, font_config_key = ?, updated_at = ?,"
                   " bbif_generation = ?, block_id = ?, codepoint_offset = ?, offset_unit = ?"
                   " WHERE book_id = ?");
    update.addBindValue(sqlText(fromUtf8(anchor.chapterHref)));
    update.addBindValue(anchor.spineIndex);
    update.addBindValue(anchor.charOffset);
    update.addBindValue(sqlText(fromUtf8(anchor.snippet)));
    update.addBindValue(sqlText(fromUtf8(anchor.contentVersion)));
    update.addBindValue(sqlText(fontConfigKey));
    update.addBindValue(now);
    update.addBindValue(sqlText(bbifGen));
    update.addBindValue(blkId);
    update.addBindValue(cpOff);
    update.addBindValue(sqlText(unit));
    update.addBindValue(sqlText(bookId));
    if (!update.exec()) {
        setError(error, update.lastError().text());
        return false;
    }
    if (update.numRowsAffected() > 0) {
        return true;
    }

    // No row yet. The foreign key refuses it when the book does not exist.
    QSqlQuery insert(db);
    insert.prepare("INSERT INTO reading_state (book_id, chapter_href, spine_index, char_offset,"
                   " snippet, content_version, font_config_key, updated_at,"
                   " bbif_generation, block_id, codepoint_offset, offset_unit)"
                   " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    insert.addBindValue(sqlText(bookId));
    insert.addBindValue(sqlText(fromUtf8(anchor.chapterHref)));
    insert.addBindValue(anchor.spineIndex);
    insert.addBindValue(anchor.charOffset);
    insert.addBindValue(sqlText(fromUtf8(anchor.snippet)));
    insert.addBindValue(sqlText(fromUtf8(anchor.contentVersion)));
    insert.addBindValue(sqlText(fontConfigKey));
    insert.addBindValue(now);
    insert.addBindValue(sqlText(bbifGen));
    insert.addBindValue(blkId);
    insert.addBindValue(cpOff);
    insert.addBindValue(sqlText(unit));
    if (!insert.exec()) {
        setError(error, insert.lastError().text());
        return false;
    }
    return true;
}

bool ReadingRepository::saveBookProgress(const QString &bookId, int percent, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET progress = ? WHERE id = ?");
    query.addBindValue(qBound(0, percent, 100));
    query.addBindValue(sqlText(bookId));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

bool ReadingRepository::loadToc(const QString &bookId, std::vector<TocRow> *rows,
                                std::vector<std::string> *chapterHrefs,
                                std::vector<std::string> *chapterTitles, QString *error) const
{
    rows->clear();
    chapterHrefs->clear();
    chapterTitles->clear();
    const QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QSqlQuery chapters(db);
    chapters.prepare("SELECT href, title FROM chapters WHERE book_id = ? ORDER BY spine_index");
    chapters.addBindValue(sqlText(bookId));
    if (!chapters.exec()) {
        setError(error, chapters.lastError().text());
        return false;
    }
    while (chapters.next()) {
        chapterHrefs->push_back(utf8(chapters.value(0).toString()));
        chapterTitles->push_back(utf8(chapters.value(1).toString()));
    }
    QSqlQuery toc(db);
    toc.prepare("SELECT level, title, href FROM toc WHERE book_id = ? ORDER BY position");
    toc.addBindValue(sqlText(bookId));
    if (!toc.exec()) {
        setError(error, toc.lastError().text());
        return false;
    }
    while (toc.next()) {
        rows->push_back(TocRow(toc.value(0).toInt(), utf8(toc.value(1).toString()),
                               utf8(toc.value(2).toString())));
    }
    return true;
}

bool ReadingRepository::touchOpened(const QString &bookId, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("UPDATE books SET last_opened_at = ? WHERE id = ?");
    query.addBindValue(qint64(QDateTime::currentDateTime().toTime_t()));
    query.addBindValue(sqlText(bookId));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such book: " + bookId);
        return false;
    }
    return true;
}

bool ReadingRepository::findLastReadable(QString *bookId, QString *error) const
{
    bookId->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT id FROM books WHERE state = ? AND native_format_version = ?"
                  " AND active_generation <> ''"
                  " ORDER BY last_opened_at DESC, added_at DESC LIMIT 1");
    query.addBindValue(sqlText(QString::fromLatin1(bookStateName(kBookReady))));
    query.addBindValue(static_cast<int>(kBbifVersion));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.next()) {
        *bookId = query.value(0).toString();
    }
    return true;
}

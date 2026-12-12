#include "selftestbookmarks.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bookmarks.h"
#include "core/bookstate.h"
#include "platform/bookmarkrepository.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-bookmarks";
/** "đoạn đầu" (Vietnamese), as a snippet that must survive the round trip. */
const char *const kSnippet = "\xC4\x91o\xE1\xBA\xA1n \xC4\x91\xE1\xBA\xA7u";

QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

bool exec(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    return query.exec(sql);
}

class BookmarksCase : public SelfTestCase
{
public:
    QString id() const { return "bookmarks"; }
    QString englishName() const { return "Bookmarks: store, order, remove"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Bookmarks"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Stores bookmarks of a generated book in a scratch database and checks their order, the chapter they point at, duplicates, removal and that they are deleted with the book.");
    }
    int timeoutMs() const { return 30000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-bookmarks";
        ImportJob::removeTree(root);
        QString details;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = run(&details);
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, error);
        }
        return SelfTestOutcome(kStatusPass, details);
    }

private:
    /** A READY book with two chapters ("One" and an untitled one). */
    static QString makeBook(QString *bookId)
    {
        BookRecord book;
        book.id = BookRepository::newBookId();
        book.format = "epub";
        book.title = "Bookmark Test";
        book.sha256 = "00";
        book.state = kBookReady;
        book.contentFormatVersion = 1;
        QString error;
        if (!BookRepository(kConnection).insertBook(book, &error)) {
            return "cannot insert the book: " + error;
        }
        const QString insert("INSERT INTO chapters (book_id, spine_index, href, title, char_count)"
                             " VALUES ('%1', %2, '%3', '%4', 100)");
        if (!exec(insert.arg(book.id).arg(0).arg("ch1.xhtml", "One")) ||
            !exec(insert.arg(book.id).arg(1).arg("ch2.xhtml", ""))) {
            return "cannot insert the chapters";
        }
        *bookId = book.id;
        return QString();
    }

    static QString checkOrder(const QList<StoredBookmark> &rows)
    {
        // Stored in the order B (ch2, 50), A (ch1, 10), C (ch1, 5), D (gone.xhtml, stored 1, 2).
        if (rows.size() != 4) {
            return QString("expected 4 bookmarks, got %1").arg(rows.size());
        }
        if (rows.at(0).anchor.charOffset != 5 || rows.at(1).anchor.charOffset != 10 ||
            rows.at(0).chapterIndex != 0 || rows.at(0).chapterTitle != "One") {
            return "chapter 1 bookmarks are not first, in offset order, with the chapter title";
        }
        if (rows.at(2).anchor.chapterHref != "gone.xhtml" || rows.at(2).chapterIndex != 1 ||
            !rows.at(2).chapterTitle.isEmpty() || rows.at(3).anchor.charOffset != 50 ||
            rows.at(3).chapterIndex != 1) {
            return "a bookmark whose chapter is gone does not fall back to its stored index";
        }
        if (rows.at(3).anchor.snippet != kSnippet || rows.at(3).anchor.contentVersion != "0123abcd" ||
            rows.at(3).createdAt <= 0) {
            return "the stored anchor of a bookmark changed on the way";
        }
        return QString();
    }

    static QString run(QString *details)
    {
        QString bookId;
        QString error = makeBook(&bookId);
        if (!error.isEmpty()) {
            return error;
        }
        BookmarkRepository repo(kConnection);
        const Anchor b = makeAnchor("ch2.xhtml", 1, 50, kSnippet, "0123abcd");
        const Anchor a = makeAnchor("ch1.xhtml", 0, 10, "a", "0123abcd");
        const Anchor c = makeAnchor("ch1.xhtml", 0, 5, "c", "0123abcd");
        const Anchor d = makeAnchor("gone.xhtml", 1, 2, "d", "0123abcd");
        int idA = 0;
        if (!repo.insert(bookId, b, "fk1-00000000000000b1", 0, &error) ||
            !repo.insert(bookId, a, "fk1-00000000000000a1", &idA, &error) ||
            !repo.insert(bookId, c, QString(), 0, &error) ||
            !repo.insert(bookId, d, QString(), 0, &error) || idA <= 0) {
            return "storing bookmarks failed: " + error;
        }
        if (scalar(QString("SELECT font_config_key FROM bookmarks WHERE id = %1").arg(idA)) !=
            "fk1-00000000000000a1") {
            return "the font_config_key of a bookmark was not stored";
        }
        QList<StoredBookmark> rows;
        if (!repo.list(bookId, &rows, &error)) {
            return "the bookmarks cannot be listed: " + error;
        }
        error = checkOrder(rows);
        if (!error.isEmpty()) {
            return error;
        }
        std::vector<Anchor> existing;
        for (int i = 0; i < rows.size(); ++i) {
            existing.push_back(rows.at(i).anchor);
        }
        if (decideBookmarkAdd(existing, a) != kBookmarkDuplicate ||
            decideBookmarkAdd(existing, makeAnchor("ch1.xhtml", 0, 11, "", "0123abcd")) != kBookmarkAdded) {
            return "the duplicate rule does not see the stored bookmarks";
        }

        // Removal: only this book's row, once.
        if (repo.remove(BookRepository::newBookId(), idA, &error) || !repo.remove(bookId, idA, &error) ||
            repo.remove(bookId, idA, &error) || !repo.list(bookId, &rows, &error) || rows.size() != 3) {
            return "removing a bookmark did not remove exactly that row";
        }
        // Refusal: a bookmark of a book that does not exist (foreign key).
        if (repo.insert(BookRepository::newBookId(), a, QString(), 0, &error)) {
            return "a bookmark was stored for a book that does not exist";
        }
        // The bookmarks go with the book.
        if (!BookRepository(kConnection).deleteBook(bookId, &error) ||
            scalar(QString("SELECT COUNT(*) FROM bookmarks WHERE book_id = '%1'").arg(bookId)) != "0") {
            return "bookmarks stayed after the book was deleted: " + error;
        }
        *details = "4 bookmarks stored with their logical anchor and font_config_key; listed by chapter "
                   "(found by href, stored index when the href is gone) then offset; Vietnamese "
                   "snippet kept; duplicate detected; removal of exactly one row of this book; "
                   "unknown book refused; bookmarks deleted with the book";
        return QString();
    }
};

} // namespace

SelfTestCase *createBookmarksSelfTest()
{
    return new BookmarksCase();
}

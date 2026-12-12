#include "selftestlibrary.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include "core/anchor.h"
#include "core/bookstate.h"
#include "core/librarypolicy.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/libraryrepository.h"
#include "platform/libraryworker.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-library";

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

/** A book with `chapters` chapters of the given character counts. */
QString addBook(const QString &title, const QString &author, BookState state,
                const QString &stateError, qint64 addedAt, qint64 openedAt,
                const QList<int> &chapters, QString *error)
{
    BookRecord record;
    record.id = BookRepository::newBookId();
    record.sha256 = record.id;   // unique enough: the importer's duplicate check is not in play
    record.title = title;
    record.author = author;
    record.format = "txt";
    record.state = state;
    record.stateError = stateError;
    record.addedAt = addedAt;
    record.contentFormatVersion = state == kBookReady ? 1 : 0;
    if (!BookRepository(kConnection).insertBook(record, error)) {
        return QString();
    }
    if (!exec(QString("UPDATE books SET last_opened_at = %1 WHERE id = '%2'")
                  .arg(openedAt).arg(record.id))) {
        *error = "cannot set last_opened_at";
        return QString();
    }
    for (int i = 0; i < chapters.size(); ++i) {
        if (!exec(QString("INSERT INTO chapters (book_id, spine_index, href, char_count)"
                          " VALUES ('%1', %2, 'c%2.html', %3)")
                      .arg(record.id).arg(i).arg(chapters.at(i)))) {
            *error = "cannot insert a chapter";
            return QString();
        }
    }
    return record.id;
}

QStringList titles(const QList<LibraryItem> &items)
{
    QStringList list;
    for (int i = 0; i < items.size(); ++i) {
        list << items.at(i).title;
    }
    return list;
}

bool writeFile(const QString &path, const char *text)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) &&
           file.write(text) > 0;
}

class LibraryCase : public SelfTestCase
{
public:
    QString id() const { return "library"; }
    QString englishName() const { return "Library: list, sort, search, delete"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Library"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Stores generated books in every state in a scratch folder and checks the three sort orders, search, the reading percentage, listing 200 books in one query, and that deleting a book removes its row, folder and cover and nothing else.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-library";
        ImportJob::removeTree(root);
        QString details;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = run(root, &details);
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, details);
    }

private:
    static QString checkOrder(const LibraryRepository &repo, LibrarySort sort,
                              const QStringList &expected)
    {
        QList<LibraryItem> items;
        QString error;
        if (!repo.listBooks(sort, QString(), &items, &error)) {
            return "list failed: " + error;
        }
        if (titles(items) != expected) {
            return QString("sort %1: got [%2], expected [%3]").arg(QString::fromLatin1(librarySortName(sort)))
                .arg(titles(items).join("|")).arg(expected.join("|"));
        }
        return QString();
    }

    static QString checkSearch(const LibraryRepository &repo, const QString &text,
                               const QStringList &expected)
    {
        QList<LibraryItem> items;
        QString error;
        if (!repo.listBooks(kSortTitle, text, &items, &error)) {
            return "search failed: " + error;
        }
        if (titles(items) != expected) {
            return QString("search '%1': got [%2], expected [%3]").arg(text)
                .arg(titles(items).join("|")).arg(expected.join("|"));
        }
        return QString();
    }

    /**
     * Book details by ID: a book that the search filter hides is still found, with the title,
     * author, state, reading percent and the stored format; an unknown or invalid ID is "not found"
     * (not a failure).
     */
    static QString checkDetailsById(const StoragePaths &paths, const LibraryRepository &repo,
                                    const QString &zebra)
    {
        QList<LibraryItem> filtered;
        QString error;
        if (!repo.listBooks(kSortTitle, "alpha", &filtered, &error)) {
            return "filtered list failed: " + error;
        }
        for (int i = 0; i < filtered.size(); ++i) {
            if (filtered.at(i).id == zebra) {
                return "the filter does not exclude the book under test";
            }
        }
        QVariantMap row;
        bool found = false;
        if (!LibraryWorker::readDetails(paths, kConnection, zebra, &row, &found, &error)) {
            return "readDetails failed: " + error;
        }
        if (!found) {
            return "details: a record that exists was not found";
        }
        if (row.value("id").toString() != zebra || row.value("title").toString() != "Zebra" ||
            row.value("author").toString() != "Ann" || row.value("state").toString() != "READY" ||
            row.value("progress").toInt() != 50 || row.value("format").toString() != "txt") {
            return "details of a filtered-out book are incomplete";
        }
        QVariantMap none;
        for (int i = 0; i < 2; ++i) {
            const QString unknown = i == 0 ? BookRepository::newBookId() : QString("../..");
            found = true;
            if (!LibraryWorker::readDetails(paths, kConnection, unknown, &none, &found, &error) ||
                found) {
                return "details: an unknown or invalid book id was found or failed";
            }
        }
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        QString error;
        QList<int> two;
        two << 100 << 300;
        QList<int> one;
        one << 50;

        const QString zebra = addBook("Zebra", "Ann", kBookReady, "", 100, 500, two, &error);
        const QString alpha = addBook("alpha 100%", "Bob_X", kBookReady, "", 300, 0, one, &error);
        const QString failed = addBook("", "", kBookFailed, "invalid_book", 200, 0, QList<int>(), &error);
        const QString delta = addBook("Delta", "Dee", kBookProcessing, "", 400, 900, QList<int>(), &error);
        if (zebra.isEmpty() || alpha.isEmpty() || failed.isEmpty() || delta.isEmpty()) {
            return "cannot store the test books: " + error;
        }
        // Zebra: chapter 2 of 2 at offset 100: (100 + 100) of 400 characters = 50 %.
        if (!ReadingRepository(kConnection).saveReadingState(
                zebra, makeAnchor("c1.html", 1, 100, "x", "v1"), QString(), &error)) {
            return "cannot store a reading position: " + error;
        }

        const LibraryRepository repo(kConnection);
        QStringList recent;
        recent << "Delta" << "Zebra" << "alpha 100%" << "";
        QStringList byTitle;
        byTitle << "" << "alpha 100%" << "Delta" << "Zebra";
        QStringList byAdded;
        byAdded << "Delta" << "alpha 100%" << "" << "Zebra";
        QString problem = checkOrder(repo, kSortRecent, recent);
        if (problem.isEmpty()) {
            problem = checkOrder(repo, kSortTitle, byTitle);
        }
        if (problem.isEmpty()) {
            problem = checkOrder(repo, kSortAdded, byAdded);
        }
        if (!problem.isEmpty()) {
            return problem;
        }

        // Search: literal text, case-insensitive for ASCII, title and author, no SQL injection.
        const QString alphaTitle = "alpha 100%";
        QStringList justAlpha;
        justAlpha << alphaTitle;
        QStringList none;
        problem = checkSearch(repo, "ZEBRA", QStringList() << "Zebra");
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "100%", justAlpha);
        }
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "%", justAlpha);
        }
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "_", justAlpha);
        }
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "bob", justAlpha);
        }
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "zzz", none);
        }
        if (problem.isEmpty()) {
            problem = checkSearch(repo, "'; DROP TABLE books; --", none);
        }
        if (!problem.isEmpty()) {
            return problem;
        }
        if (scalar("SELECT COUNT(*) FROM books") != "4") {
            return "a search changed the books table";
        }

        problem = checkDetailsById(paths, repo, zebra);
        if (!problem.isEmpty()) {
            return problem;
        }

        // Progress and FAILED reason.
        QList<LibraryItem> items;
        if (!repo.listBooks(kSortTitle, QString(), &items, &error) || items.size() != 4) {
            return "list failed: " + error;
        }
        if (items.at(0).state != "FAILED" || items.at(0).stateError != "invalid_book" ||
            items.at(0).progress != -1) {
            return "the FAILED row does not carry its reason code";
        }
        if (items.at(1).progress != -1 || items.at(3).progress != 50) {
            return QString("progress: alpha %1 (expected -1), Zebra %2 (expected 50)")
                .arg(items.at(1).progress).arg(items.at(3).progress);
        }

        // Delete one book: row, rows that belong to it, its folder and its cover; not the others.
        if (!writeFile(paths.originalDirectory(zebra) + "/zebra.txt", "x") ||
            !writeFile(paths.bookDirectory(zebra) + "/content/chapters/0000.html", "<p>x</p>") ||
            !writeFile(paths.coverDirectory(zebra) + "/thumb.jpg", "x") ||
            !writeFile(paths.originalDirectory(alpha) + "/alpha.txt", "x") ||
            !writeFile(paths.coverDirectory(alpha) + "/thumb.jpg", "x")) {
            return "cannot create the test folders";
        }
        // Files of a book: the original is there, the content is not; then a manifest
        // appears; an unknown generation, an invalid id and a missing original are not "present".
        {
            QVariantMap v = LibraryWorker::checkFiles(paths, kConnection, zebra, QString());
            if (!v.value("originalPresent").toBool() || v.value("contentPresent").toBool() ||
                !v.value("available").toBool()) {
                return "checkFiles: original only is wrong";
            }
            if (!writeFile(paths.optimizedGenerationDirectory(zebra, "gen-1") + "/manifest.json", "{}")) {
                return "cannot create the test manifest";
            }
            v = LibraryWorker::checkFiles(paths, kConnection, zebra, "gen-1");
            if (!v.value("contentPresent").toBool() ||
                LibraryWorker::checkFiles(paths, kConnection, zebra, "gen-2").value("contentPresent").toBool() ||
                LibraryWorker::checkFiles(paths, kConnection, zebra, "../x").value("contentPresent").toBool()) {
                return "checkFiles: content check is wrong";
            }
            v = LibraryWorker::checkFiles(paths, kConnection, "../..", "gen-1");
            if (v.value("available").toBool() ||
                LibraryWorker::checkFiles(paths, kConnection, BookRepository::newBookId(), "gen-1")
                    .value("available").toBool()) {
                return "checkFiles: an invalid or unknown book is reported as available";
            }
        }
        if (!LibraryWorker::removeBook(paths, kConnection, zebra, &error)) {
            return "removeBook failed: " + error;
        }
        if (scalar(QString("SELECT COUNT(*) FROM books WHERE id = '%1'").arg(zebra)) != "0" ||
            scalar(QString("SELECT COUNT(*) FROM chapters WHERE book_id = '%1'").arg(zebra)) != "0" ||
            scalar(QString("SELECT COUNT(*) FROM reading_state WHERE book_id = '%1'").arg(zebra)) != "0") {
            return "rows of the deleted book are left";
        }
        if (QFileInfo(paths.bookDirectory(zebra)).exists() ||
            QFileInfo(paths.coverDirectory(zebra)).exists()) {
            return "files of the deleted book are left";
        }
        if (!QFileInfo(paths.originalDirectory(alpha) + "/alpha.txt").isFile() ||
            !QFileInfo(paths.coverDirectory(alpha) + "/thumb.jpg").isFile() ||
            scalar("SELECT COUNT(*) FROM books") != "3" ||
            scalar(QString("SELECT COUNT(*) FROM chapters WHERE book_id = '%1'").arg(alpha)) != "1") {
            return "another book was touched by the delete";
        }
        if (LibraryWorker::removeBook(paths, kConnection, zebra, &error) ||
            LibraryWorker::removeBook(paths, kConnection, "../..", &error) ||
            LibraryWorker::removeBook(paths, kConnection, QString(), &error)) {
            return "an unknown or invalid book id was accepted";
        }
        // A FAILED row and one that never finished (PROCESSING) can be deleted too.
        if (!LibraryWorker::removeBook(paths, kConnection, failed, &error) ||
            !LibraryWorker::removeBook(paths, kConnection, delta, &error) ||
            scalar("SELECT COUNT(*) FROM books") != "1") {
            return "a FAILED or PROCESSING book could not be deleted: " + error;
        }

        // 200 books in one query: the model holds one small map per book, no cover.
        if (!QSqlDatabase::database(kConnection, false).transaction()) {
            return "cannot start a transaction";
        }
        QList<int> chapters;
        for (int i = 0; i < 20; ++i) {
            chapters << 1000;
        }
        for (int i = 0; i < 200; ++i) {
            if (addBook(QString("Book %1").arg(i), "Author", kBookReady, "", 1000 + i, 0, chapters,
                        &error).isEmpty()) {
                QSqlDatabase::database(kConnection, false).rollback();
                return "cannot store book " + QString::number(i) + ": " + error;
            }
        }
        if (!QSqlDatabase::database(kConnection, false).commit()) {
            return "cannot commit the 200 books";
        }
        QElapsedTimer clock;
        clock.start();
        if (!repo.listBooks(kSortRecent, QString(), &items, &error) || items.size() != 201) {
            return QString("listing 200 books returned %1: %2").arg(items.size()).arg(error);
        }
        const qint64 listMs = clock.elapsed();

        *details = QString("three sort orders and the search (literal %, _ and quote) correct; "
                           "progress 50 % from the stored position; FAILED reason code carried; "
                           "details by id complete for a book the filter hides; "
                           "delete removed row, chapters, position, folder and cover and nothing "
                           "else; unknown and invalid ids refused; 201 books listed in %1 ms")
                       .arg(listMs);
        return QString();
    }
};

} // namespace

SelfTestCase *createLibrarySelfTest()
{
    return new LibraryCase();
}

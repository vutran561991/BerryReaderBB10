#include "selftestreading.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bookstate.h"
#include "core/readingplan.h"
#include "core/tocview.h"
#include "core/zipfixture.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-reading";

/** A three chapter EPUB with Vietnamese text (generated; not a real book). */
std::string threeChapterEpub()
{
    std::vector<ZipFixtureEntry> files;
    ZipFixtureEntry mimetype("mimetype", "application/epub+zip");
    mimetype.deflate = false;
    files.push_back(mimetype);
    files.push_back(ZipFixtureEntry("META-INF/container.xml",
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>"));
    files.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Reading Test</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>vi</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000042</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c3\" href=\"ch3.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/><itemref idref=\"c3\"/></spine></package>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml",
        "<html><body><p>Ch\xC6\xB0\xC6\xA1ng m\xE1\xBB\x99t.</p></body></html>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch2.xhtml",
        "<html><body><p>Ch\xC6\xB0\xC6\xA1ng hai, \xC4\x91o\xE1\xBA\xA1n \xC4\x91\xE1\xBA\xA7u.</p></body></html>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch3.xhtml",
        "<html><body><p>Ch\xC6\xB0\xC6\xA1ng ba.</p></body></html>"));
    return buildZipFixture(files);
}

QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

class ReadingCase : public SelfTestCase
{
public:
    QString id() const { return "reading"; }
    QString englishName() const { return "Reading session: chapters, saved position"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Reading session"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports a generated three chapter EPUB into a scratch folder and checks the chapter list, reading each chapter, saving and restoring the reading position, and that a book that is not ready is refused.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-reading";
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
    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const std::string epub = threeChapterEpub();
        const QString file = root + "/source/reading.epub";
        QFile out(file);
        if (!QDir().mkpath(root + "/source") || !out.open(QIODevice::WriteOnly) ||
            out.write(epub.data(), static_cast<qint64>(epub.size())) != static_cast<qint64>(epub.size())) {
            return "cannot write the generated EPUB";
        }
        out.close();

        FixtureImporter job(paths, kConnection);
        const ImportOutcome done = job.run(file);
        if (done.status != kImportDone || done.bookId.isEmpty()) {
            return QString("import: status %1, %2 %3").arg(done.status)
                .arg(importErrorName(done.error)).arg(done.detail);
        }
        const QString bookId = done.bookId;

        // The reader never builds: the fixture ran the queue, so the book is READY.
        QString error;
        ReadingRepository repo(kConnection);
        ReadingBook book;
        if (repo.loadBook(bookId, &book, &error) != kReadingOk || book.chapterHrefs.size() != 3 ||
            book.hasPosition || book.title != "Reading Test") {
            return "the chapter list or the title of the imported book is wrong: " + error;
        }

        // Table of contents: the generated book has no nav/NCX, so every chapter is one
        // entry in spine order (the "Chapter n" fallback the TXT and MOBI 6 books also get).
        std::vector<TocRow> tocRows;
        std::vector<std::string> tocHrefs;
        std::vector<std::string> tocTitles;
        if (!repo.loadToc(bookId, &tocRows, &tocHrefs, &tocTitles, &error)) {
            return "the table of contents cannot be read: " + error;
        }
        const std::vector<TocItem> toc = buildTocItems(tocRows, tocHrefs, tocTitles);
        if (toc.size() != 3 || toc[0].spineIndex != 0 || toc[2].spineIndex != 2 || !toc[1].fragment.empty()) {
            return QString("the table of contents fallback has %1 entries").arg(toc.size());
        }
        QString last;
        if (!repo.findLastReadable(&last, &error) || last != bookId) {
            return "the READY book is not the one \"continue reading\" finds: " + error;
        }

        // Save a position in chapter 2, restore it, then overwrite it with a later one.
        const Anchor first = makeAnchor(utf8(book.chapterHrefs.at(1)), 1, 7,
                                        "\xC4\x91o\xE1\xBA\xA1n \xC4\x91\xE1\xBA\xA7u", "0123abcd");
        if (!repo.saveReadingState(bookId, first, "fk1-0000000000000001", &error) ||
            scalar(QString("SELECT font_config_key FROM reading_state WHERE book_id = '%1'").arg(bookId))
                != "fk1-0000000000000001") {
            return "saving the position (with its font_config_key) failed: " + error;
        }
        ReadingBook again;
        if (repo.loadBook(bookId, &again, &error) != kReadingOk || !again.hasPosition ||
            again.position.chapterHref != first.chapterHref || again.position.spineIndex != 1 ||
            again.position.charOffset != 7 || again.position.snippet != first.snippet ||
            again.position.contentVersion != "0123abcd") {
            return "the stored position was not restored as saved";
        }
        std::vector<std::string> hrefs;
        for (int i = 0; i < again.chapterHrefs.size(); ++i) {
            hrefs.push_back(utf8(again.chapterHrefs.at(i)));
        }
        if (resolveChapterIndex(hrefs, again.position.chapterHref, again.position.spineIndex) != 1) {
            return "the saved position does not point at chapter 2";
        }
        const Anchor second = makeAnchor(utf8(book.chapterHrefs.at(2)), 2, 3, "ba", "0123abcd");
        if (!repo.saveReadingState(bookId, second, "fk1-0000000000000002", &error) ||
            scalar(QString("SELECT COUNT(*) FROM reading_state WHERE book_id = '%1'").arg(bookId)) != "1" ||
            scalar(QString("SELECT font_config_key FROM reading_state WHERE book_id = '%1'").arg(bookId))
                != "fk1-0000000000000002") {
            return "a second save did not replace the first position: " + error;
        }
        ReadingBook latest;
        if (repo.loadBook(bookId, &latest, &error) != kReadingOk || latest.position.spineIndex != 2 ||
            latest.position.charOffset != 3) {
            return "the second position was not restored";
        }
        if (!repo.touchOpened(bookId, &error) ||
            scalar(QString("SELECT last_opened_at FROM books WHERE id = '%1'").arg(bookId)).toLongLong() <= 0) {
            return "last_opened_at was not set";
        }

        // Refusals: a stranger, a book that is not ready, a book without a generation.
        ReadingBook none;
        if (repo.loadBook(BookRepository::newBookId(), &none, &error) != kReadingNoSuchBook ||
            repo.loadBook("not-a-uuid", &none, &error) != kReadingNoSuchBook) {
            return "an unknown book was not refused";
        }
        BookRecord pending;
        pending.id = BookRepository::newBookId();
        pending.sha256 = "00";
        pending.state = kBookProcessing;
        if (!BookRepository(kConnection).insertBook(pending, &error) ||
            repo.loadBook(pending.id, &none, &error) != kReadingNotReady) {
            return "a book that is still PROCESSING was not refused: " + error;
        }
        if (repo.saveReadingState(BookRepository::newBookId(), first, QString(), &error)) {
            return "a position was saved for a book that does not exist";
        }

        // The position goes with the book.
        if (!BookRepository(kConnection).deleteBook(bookId, &error) ||
            scalar(QString("SELECT COUNT(*) FROM reading_state WHERE book_id = '%1'").arg(bookId)) != "0") {
            return "the position stayed after the book was deleted";
        }
        *details = "title and chapter list loaded from the queue-built book; table of contents "
                   "falls back to one entry per chapter; position saved with its font_config_key, "
                   "restored and replaced (one row per book); the saved chapter is found by its href; "
                   "unknown, not ready and path-like ids refused; position deleted with the book; "
                   "\"continue reading\" finds the READY book";
        return QString();
    }

    static std::string utf8(const QString &text)
    {
        const QByteArray bytes = text.toUtf8();
        return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    }
};

} // namespace

SelfTestCase *createReadingSelfTest()
{
    return new ReadingCase();
}

#include "selftesttxt.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>

#include "core/bookstate.h"
#include "core/importpolicy.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-txt";

/** "Tiếng Việt" and "Xin chào" in UTF-8, with markup characters that must come out escaped. */
const char *const kVietnamese = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t\n\nXin ch\xC3\xA0o <b>&</b>\n";
bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) &&
           file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

int countEntries(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden |
                                  QDir::System).size();
}

QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

/** The file as UTF-16 little endian with a byte order mark. */
QByteArray utf16le(const QString &text)
{
    QByteArray bytes("\xFF\xFE", 2);
    for (int i = 0; i < text.size(); ++i) {
        const ushort unit = text.at(i).unicode();
        bytes.append(static_cast<char>(unit & 0xFF));
        bytes.append(static_cast<char>(unit >> 8));
    }
    return bytes;
}

QString describe(const ImportOutcome &outcome)
{
    return QString("status %1, %2 (%3)").arg(outcome.status).arg(importErrorName(outcome.error))
        .arg(outcome.detail);
}

/** Imports `bytes` as `<name>.txt` and returns the outcome; `file` gets the source path. */
ImportOutcome importText(FixtureImporter *job, const StoragePaths &paths, const QString &name,
                         const QByteArray &bytes)
{
    const QString file = paths.root() + "/source/" + name + ".txt";
    if (!writeFile(file, bytes)) {
        return ImportOutcome();
    }
    return job->run(file);
}

class TxtCase : public SelfTestCase
{
public:
    QString id() const { return "txt"; }
    QString englishName() const { return "TXT import: encodings, chapters, FAILED reasons, 10 MB file"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "TXT import"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports generated text files (UTF-8, UTF-16, Windows-1252, hostile markup, a 10 MB file, a binary file) and checks that they end READY or FAILED with the right content.");
    }
    int timeoutMs() const { return 240000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-txt";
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
    /** An imported text must be READY (built by the queue) and load in the reading session. */
    static QString checkReady(const StoragePaths &paths, const ImportOutcome &done,
                              const QString &expectedTitle)
    {
        (void)paths;
        if (done.status != kImportDone || done.bookId.isEmpty()) {
            return "import: " + describe(done);
        }
        const QString where = QString(" WHERE id = '%1'").arg(done.bookId);
        if (scalar("SELECT state FROM books" + where) != "READY" ||
            scalar("SELECT title FROM books" + where) != expectedTitle ||
            scalar("SELECT cover_source FROM books" + where) != "none" ||
            scalar("SELECT active_generation FROM books" + where).isEmpty()) {
            return "the stored row is not READY with the file name as title, no cover and a generation";
        }
        ReadingRepository repo(kConnection);
        ReadingBook book;
        QString error;
        if (repo.loadBook(done.bookId, &book, &error) != kReadingOk || book.chapterHrefs.isEmpty() ||
            book.chapterHrefs.at(0) != "part-0001" || book.title != expectedTitle) {
            return "the reading session cannot load the imported book: " + error;
        }
        return QString();
    }

    static QString checkEncodings(FixtureImporter *job, const StoragePaths &paths)
    {
        // UTF-8 with a byte order mark; the mark is not text.
        ImportOutcome done = importText(job, paths, "viet_utf8", QByteArray("\xEF\xBB\xBF") + kVietnamese);
        QString error = checkReady(paths, done, "viet utf8");
        if (!error.isEmpty()) {
            return "UTF-8: " + error;
        }

        // UTF-16 little endian with a byte order mark.
        done = importText(job, paths, "viet_utf16", utf16le(QString::fromUtf8(kVietnamese)));
        error = checkReady(paths, done, "viet utf16");
        if (!error.isEmpty()) {
            return "UTF-16: " + error;
        }

        // Not UTF-8, no mark: the default fallback is Windows-1252.
        done = importText(job, paths, "cafe_1252", "caf\xE9\n");
        error = checkReady(paths, done, "cafe 1252");
        if (!error.isEmpty()) {
            return "Windows-1252: " + error;
        }
        return QString();
    }

    static QString checkFailures(FixtureImporter *job, const StoragePaths &paths)
    {
        struct Case { const char *name; QByteArray bytes; const char *reason; ImportError error; };
        const Case cases[] = {
            { "binary", QByteArray("PK\x03\x04\0\0text\0\0", 12), "invalid_book", kImportErrorInvalidBook },
            { "blank", QByteArray("  \n\t\n\r\n \x01 \n"), "no_content", kImportErrorInvalidBook },
        };
        for (std::size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            const ImportOutcome done = importText(job, paths, cases[i].name, cases[i].bytes);
            const QString where = QString(" WHERE id = '%1'").arg(done.bookId);
            if (done.status != kImportFailed || done.error != cases[i].error || done.bookId.isEmpty() ||
                scalar("SELECT state FROM books" + where) != "FAILED" ||
                scalar("SELECT state_error FROM books" + where) != cases[i].reason ||
                !QFileInfo(paths.root() + "/source/" + cases[i].name + ".txt").isFile() ||
                QFileInfo(paths.originalDirectory(done.bookId)).exists()) {
                return QString("%1: expected FAILED \"%2\" with the file in place: %3")
                    .arg(cases[i].name, cases[i].reason, describe(done));
            }
        }
        return countEntries(paths.tmpDirectory()) == 0 ? QString() : QString("tmp/ is not empty after failed imports");
    }

    /** 10 MB written chunk by chunk (nothing of it is held whole), converted in about 50 KB chapters. */
    static QString checkLarge(FixtureImporter *job, const StoragePaths &paths, QString *summary)
    {
        const QString file = paths.root() + "/source/large.txt";
        QFile out(file);
        if (!QDir().mkpath(paths.root() + "/source") || !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return "cannot create large.txt";
        }
        QByteArray chunk;
        for (int i = 0; i < 800; ++i) {   // 800 lines of 81 bytes: 78 letters, a two-byte letter, a line feed
            chunk.append(QByteArray(78, static_cast<char>('a' + i % 26)));
            chunk.append("\xC3\xA0\n");
        }
        const int chunks = int((10LL * 1024 * 1024) / chunk.size()) + 1;
        for (int c = 0; c < chunks; ++c) {
            if (out.write(chunk) != chunk.size()) {
                return "cannot write large.txt";
            }
        }
        out.close();
        QElapsedTimer timer;
        timer.start();
        const ImportOutcome done = job->run(file);
        const qint64 totalMs = timer.elapsed();
        if (done.status != kImportDone || done.bytes < 10LL * 1024 * 1024) {
            return "10 MB import: " + describe(done);
        }
        const QString byBook = QString(" WHERE book_id = '%1'").arg(done.bookId);
        const int rows = scalar("SELECT count(*) FROM chapters" + byBook).toInt();
        // About 50 KB per chapter: a 10 MB file gives roughly 200 of them.
        if (rows < 150 || rows > 400) {
            return QString("10 MB: %1 chapter rows").arg(rows);
        }
        *summary = QString("%1 chapters from %2 KB in %3 ms (registration parse %4 ms)")
                       .arg(rows).arg(done.bytes / 1024).arg(totalMs).arg(done.parseMs);
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        FixtureImporter job(paths, kConnection);
        QString error = checkEncodings(&job, paths);
        if (error.isEmpty()) {
            error = checkFailures(&job, paths);
        }
        QString large;
        if (error.isEmpty()) {
            error = checkLarge(&job, paths, &large);
        }
        if (!error.isEmpty()) {
            return error;
        }
        *details = "UTF-8 (byte order mark), UTF-16 and Windows-1252 files registered, built by the queue "
                   "and loaded through ReadingRepository; binary and blank files FAILED (\"invalid_book\", "
                   "\"no_content\") with the file in place; 10 MB file: " + large;
        return QString();
    }
};

} // namespace

SelfTestCase *createTxtSelfTest()
{
    return new TxtCase();
}

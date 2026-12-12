#include "selftestmobiparse.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>

#include "core/importpolicy.h"
#include "core/mobifixture.h"
#include "epubsamples.h"
#include "platform/bookprocessor.h"
#include "platform/database.h"
#include "platform/bookprocessor.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-mobi";

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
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

QString describe(const ImportOutcome &outcome)
{
    return QString("status %1, %2 (%3)").arg(outcome.status).arg(importErrorName(outcome.error))
        .arg(outcome.detail);
}

/** Writes `bytes` as source/<fileName> and imports it. */
ImportOutcome importBook(FixtureImporter *job, const StoragePaths &paths, const QString &fileName,
                         const std::string &bytes)
{
    const QString file = paths.root() + "/source/" + fileName;
    QFile out(file);
    if (!QDir().mkpath(paths.root() + "/source") || !out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        out.write(bytes.data(), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size())) {
        ImportOutcome failed;
        failed.detail = "cannot write " + fileName;
        return failed;
    }
    out.close();
    return job->run(file);
}

class MobiParseCase : public SelfTestCase
{
public:
    QString id() const { return "mobi"; }
    QString englishName() const { return "MOBI import: MOBI 6, KF8, PalmDOC, DRM and broken files"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "MOBI import"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports generated MOBI, AZW3 and PRC books (and DRM, damaged and non-book files) and checks that they end READY or FAILED with the right content.");
    }
    int timeoutMs() const { return 120000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-mobi";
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
    /**
     * A READY book (built by the queue) with the fixture's EXTH metadata (title, author, ISBN,
     * language), an embedded cover when `cover`, and at least one chapter row.
     */
    static QString checkReady(const StoragePaths &paths, const ImportOutcome &done, const QString &name,
                              bool cover)
    {
        if (done.status != kImportDone || done.bookId.isEmpty()) {
            return name + ": " + describe(done);
        }
        const QString where = QString(" WHERE id = '%1'").arg(done.bookId);
        if (scalar("SELECT state FROM books" + where) != "READY" ||
            scalar("SELECT title FROM books" + where) != QString::fromUtf8(kMobiFixtureTitle) ||
            scalar("SELECT author FROM books" + where) != QString::fromUtf8(kMobiFixtureAuthor) ||
            scalar("SELECT isbn FROM books" + where) != kMobiFixtureIsbn ||
            scalar("SELECT language FROM books" + where) != kMobiFixtureLanguage) {
            return name + ": the row is not READY with the EXTH title, author, ISBN and language";
        }
        if (cover && (scalar("SELECT cover_source FROM books" + where) != "embedded" ||
                      !QFileInfo(paths.coverFile(done.bookId)).isFile() ||
                      !QFileInfo(paths.thumbnailFile(done.bookId)).isFile())) {
            return name + ": the EXTH cover was not stored";
        }
        if (scalar(QString("SELECT count(*) FROM chapters WHERE book_id = '%1'").arg(done.bookId)).toInt() < 1) {
            return name + ": the activation stored no chapter";
        }
        return QString();
    }

    static QString checkBooks(FixtureImporter *job, const StoragePaths &paths, const std::string &jpeg,
                              QString *mobiBook)
    {
        const ImportOutcome mobi = importBook(job, paths, "book.mobi", mobi6Fixture(jpeg));
        QString error = checkReady(paths, mobi, "MOBI 6", true);
        if (!error.isEmpty()) {
            return error;
        }
        *mobiBook = mobi.bookId;

        const ImportOutcome kf8 = importBook(job, paths, "book.azw3", kf8Fixture(jpeg));
        error = checkReady(paths, kf8, "KF8", true);
        if (!error.isEmpty()) {
            return error;
        }

        const std::string text = std::string("First line of an old Palm book.\n\nSecond paragraph ") +
                                 kMobiFixtureText + "\n";
        const ImportOutcome palm = importBook(job, paths, "old.prc", palmDocFixture("Old_Palm_Book", text));
        const QString where = QString(" WHERE id = '%1'").arg(palm.bookId);
        if (palm.status != kImportDone || scalar("SELECT state FROM books" + where) != "READY" ||
            scalar("SELECT title FROM books" + where) != "Old Palm Book") {
            return "PalmDOC: not READY with the database name as title: " +
                   describe(palm);
        }

        const ImportOutcome exth = importBook(job, paths, "badexth.mobi", badExthLengthFixture(jpeg));
        if (exth.status != kImportDone ||
            scalar(QString("SELECT state FROM books WHERE id = '%1'").arg(exth.bookId)) != "READY") {
            return "a broken EXTH header should still give a READY book: " + describe(exth);
        }
        return QString();
    }

    static QString checkRefusals(FixtureImporter *job, const StoragePaths &paths, const std::string &jpeg)
    {
        struct Case { const char *file; std::string bytes; const char *reason; ImportError error; };
        const Case cases[] = {
            { "drm.mobi", mobi6Fixture(jpeg, true), "drm", kImportErrorProtected },
            { "memo.prc", nonBookPalmFixture(), "invalid_book", kImportErrorInvalidBook },
            { "truncated.mobi", truncatedHeaderFixture(), "invalid_book", kImportErrorInvalidBook },
            { "records.azw3", hugeRecordCountFixture(), "invalid_book", kImportErrorInvalidBook },
            { "backwards.mobi", backwardOffsetsFixture(), "invalid_book", kImportErrorInvalidBook },
            { "hugetext.mobi", hugeTextFixture(), "too_large", kImportErrorTooLarge },
        };
        for (std::size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            const QString file = QString::fromLatin1(cases[i].file);
            const ImportOutcome done = importBook(job, paths, file, cases[i].bytes);
            const QString where = QString(" WHERE id = '%1'").arg(done.bookId);
            if (done.status != kImportFailed || done.error != cases[i].error || done.bookId.isEmpty() ||
                scalar("SELECT state FROM books" + where) != "FAILED" ||
                scalar("SELECT state_error FROM books" + where) != cases[i].reason ||
                !QFileInfo(paths.root() + "/source/" + file).isFile() ||
                QFileInfo(paths.originalDirectory(done.bookId)).exists() ||
                QFileInfo(paths.coverDirectory(done.bookId)).exists()) {
                return QString("%1: expected FAILED \"%2\" with the file in place: %3")
                    .arg(file, cases[i].reason, describe(done));
            }
        }
        // A Palm database named .pdb is not an importable format at all.
        const ImportOutcome pdb = importBook(job, paths, "random.pdb", nonBookPalmFixture());
        if (pdb.status != kImportFailed || pdb.error != kImportErrorUnsupportedFormat) {
            return "random.pdb: expected unsupported_format: " + describe(pdb);
        }
        return countEntries(paths.tmpDirectory()) == 0 ? QString() : QString("tmp/ is not empty after the refusals");
    }

    /** A reset of the details keeps the MOBI book READY; a cancel while registering adds no book. */
    static QString checkResetAndCancel(FixtureImporter *job, const StoragePaths &paths, const QString &bookId,
                                       const std::string &jpeg)
    {
        const BookProcessOutcome reset = BookProcessor(paths, kConnection).resetDetails(bookId, 0);
        if (reset.status != kImportDone || !reset.parsed ||
            scalar(QString("SELECT state FROM books WHERE id = '%1'").arg(bookId)) != "READY") {
            return "resetting the MOBI book's details did not keep it READY: " + reset.detail;
        }
        const QString booksBefore = scalar("SELECT count(*) FROM books");
        const QString file = paths.root() + "/source/cancel.mobi";
        const std::string bytes = badExthRecordFixture(jpeg);
        QFile out(file);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            out.write(bytes.data(), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size())) {
            return "cannot write cancel.mobi";
        }
        out.close();
        const QAtomicInt stop(1);
        const ImportOutcome cancelled = job->run(file, &stop);
        if (cancelled.status != kImportCancelled || scalar("SELECT count(*) FROM books") != booksBefore ||
            countEntries(paths.tmpDirectory()) != 0) {
            return "a cancel while registering did not leave the library as it was";
        }
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const std::string jpeg = drawnImage("JPEG", 300, 450);
        if (jpeg.empty()) {
            return "the JPEG encoder is missing (cannot draw the cover)";
        }
        FixtureImporter job(paths, kConnection);
        QElapsedTimer timer;
        timer.start();
        QString mobiBook;
        QString error = checkBooks(&job, paths, jpeg, &mobiBook);
        const qint64 booksMs = timer.elapsed();
        if (error.isEmpty()) {
            error = checkRefusals(&job, paths, jpeg);
        }
        if (error.isEmpty()) {
            error = checkResetAndCancel(&job, paths, mobiBook, jpeg);
        }
        if (!error.isEmpty()) {
            return error;
        }
        *details = QString("MOBI 6, KF8 (.azw3) and PalmDOC (.prc) READY through the queue with EXTH metadata, "
                           "cover and chapters (%1 ms for the four imports); DRM FAILED \"drm\"; non-book, "
                           "truncated, huge record count and backward offsets FAILED \"invalid_book\"; "
                           "1 GB declared text FAILED \"too_large\"; .pdb not importable; broken EXTH READY; "
                           "details reset keeps READY; cancel while registering adds no book").arg(booksMs);
        return QString();
    }
};

} // namespace

SelfTestCase *createMobiParseSelfTest()
{
    return new MobiParseCase();
}

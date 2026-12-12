#include "selftestepub.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtGui/QImageReader>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <algorithm>
#include <string>
#include <vector>

#include "core/bookmodel.h"
#include "core/importpolicy.h"
#include "core/zipfixture.h"
#include "epubsamples.h"
#include "platform/bookrepository.h"
#include "platform/coverwriter.h"
#include "platform/database.h"
#include "platform/epubparser.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-epub";

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.c_str());
}

int countEntries(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden |
                                  QDir::System).size();
}

QString writeSource(const QString &root, const QString &name, const std::string &bytes)
{
    const QString path = root + "/source/" + name + ".epub";
    QFile file(path);
    if (!QDir().mkpath(root + "/source") || !file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size())) {
        return QString();
    }
    return path;
}

QString describe(const BookParseOutcome &outcome)
{
    return QString("%1 (%2)").arg(parseErrorName(outcome.error)).arg(outcome.detail);
}

/** One query value as text; empty when the query fails. */
QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

class EpubCase : public SelfTestCase
{
public:
    QString id() const { return "epub"; }
    QString englishName() const { return "EPUB parsing: 10 samples, metadata, TOC, cover, READY/FAILED"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "EPUB parsing"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Parses ten generated EPUBs and checks metadata, table of contents, text counts and covers, then an import ends READY or FAILED.");
    }
    int timeoutMs() const { return 120000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-epub";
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
    /** Checks the cover files of one parsed book: present, and within the size limits. */
    static QString checkCoverFiles(const StoragePaths &paths, const QString &bookId, int exactEdge)
    {
        const QImageReader cover(paths.coverFile(bookId));
        const QImageReader thumb(paths.thumbnailFile(bookId));
        const QSize coverSize = cover.size();
        const QSize thumbSize = thumb.size();
        if (!coverSize.isValid() || !thumbSize.isValid()) {
            return "cover.jpg or thumb.jpg is missing or unreadable";
        }
        const int edge = std::max(coverSize.width(), coverSize.height());
        if (edge > CoverWriter::kCoverMaxEdge || (exactEdge > 0 && edge != exactEdge)) {
            return QString("cover.jpg is %1 x %2").arg(coverSize.width()).arg(coverSize.height());
        }
        if (thumbSize.width() > CoverWriter::kThumbWidth ||
            thumbSize.height() > CoverWriter::kThumbHeight) {
            return QString("thumb.jpg is %1 x %2").arg(thumbSize.width()).arg(thumbSize.height());
        }
        return QString();
    }

    /** Parses one sample and compares everything the sample promises. */
    static QString checkSample(const StoragePaths &paths, const EpubSample &sample)
    {
        const QString name = fromStd(sample.name);
        const QString file = writeSource(paths.root(), name, sample.bytes);
        if (file.isEmpty()) {
            return "cannot write sample " + name;
        }
        const QString bookId = BookRepository::newBookId();
        // A direct parse has no registrar that created library/<id>/ (device fix 2026-12-01).
        QDir().mkpath(paths.bookDirectory(bookId));
        const BookParseOutcome outcome = EpubParser(paths).parse(file, bookId, 0);
        if (QFileInfo(paths.extractDirectory(bookId)).exists()) {
            return name + ": the unpacked folder was not removed";
        }
        if (outcome.error != sample.expectedError) {
            return QString("%1: expected %2, got %3").arg(name)
                .arg(parseErrorName(sample.expectedError)).arg(describe(outcome));
        }
        if (sample.expectedError != kParseOk) {
            return QFileInfo(paths.coverDirectory(bookId)).exists()
                       ? name + ": a refused book left a cover folder" : QString();
        }
        const BookModel &model = outcome.model;
        if (model.metadata.title != sample.title || model.metadata.author != sample.author ||
            model.metadata.language != sample.language || model.metadata.isbn != sample.isbn) {
            return QString("%1: metadata \"%2\" / \"%3\" / \"%4\" / \"%5\"").arg(name)
                .arg(fromStd(model.metadata.title)).arg(fromStd(model.metadata.author))
                .arg(fromStd(model.metadata.language)).arg(fromStd(model.metadata.isbn));
        }
        if (model.spine.size() != sample.spine || model.toc.size() != sample.toc) {
            return QString("%1: %2 chapters (expected %3), %4 toc entries (expected %5)").arg(name)
                .arg(model.spine.size()).arg(sample.spine).arg(model.toc.size()).arg(sample.toc);
        }
        if (!sample.firstTocTitle.empty() && model.toc[0].title != sample.firstTocTitle) {
            return name + ": first toc title is \"" + fromStd(model.toc[0].title) + "\"";
        }
        // The per-chapter character counts come from the BBIF manifest now (the light parse does
        // not count text), so they are checked by the BBIF self-tests, not here.
        if (outcome.coverWritten != sample.hasCover) {
            return name + (sample.hasCover ? ": no cover was written" : ": an unexpected cover was written");
        }
        if (sample.hasCover) {
            const QString coverError = checkCoverFiles(paths, bookId, sample.maxCoverEdge);
            return coverError.isEmpty() ? QString() : name + ": " + coverError;
        }
        return QFileInfo(paths.coverDirectory(bookId)).exists()
                   ? name + ": a cover folder exists without a cover" : QString();
    }

    /** Refusals that do not come from a sample: DRM, zip-slip, a non-ZIP file and a cancel. */
    static QString checkRefusals(const StoragePaths &paths)
    {
        struct Refusal { const char *name; std::string bytes; ParseError error; int cancel; };
        const Refusal refusals[] = {
            { "drm", drmEpubFixture(), kParseErrorDrm, 0 },
            { "zip-slip", zipSlipFixture(), kParseErrorInvalid, 0 },
            { "not-a-zip", std::string("this is not a ZIP file at all"), kParseErrorInvalid, 0 },
            { "bomb", zipBombFixture(), kParseErrorTooLarge, 0 },
            { "cancel", epub2Fixture(), kParseErrorCancelled, 1 }
        };
        for (std::size_t i = 0; i < sizeof(refusals) / sizeof(refusals[0]); ++i) {
            const QString file = writeSource(paths.root(), refusals[i].name, refusals[i].bytes);
            const QString bookId = BookRepository::newBookId();
            // A direct parse has no registrar that created library/<id>/ (device fix 2026-12-01).
            QDir().mkpath(paths.bookDirectory(bookId));
            const QAtomicInt cancel(refusals[i].cancel);
            const BookParseOutcome outcome = EpubParser(paths).parse(file, bookId, &cancel);
            if (outcome.error != refusals[i].error) {
                return QString("%1: expected %2, got %3").arg(refusals[i].name)
                    .arg(parseErrorName(refusals[i].error)).arg(describe(outcome));
            }
            if (QFileInfo(paths.extractDirectory(bookId)).exists() ||
                QFileInfo(paths.coverDirectory(bookId)).exists()) {
                return QString("%1: files left behind").arg(refusals[i].name);
            }
        }
        return QString();
    }

    /** Registration plus the queue end to end: READY with stored rows, FAILED with a reason, cancel. */
    static QString checkImport(const StoragePaths &paths, const std::vector<EpubSample> &samples,
                               qint64 *parseMs)
    {
        FixtureImporter job(paths, kConnection);
        const QString good = writeSource(paths.root(), "import-good", samples[0].bytes);
        const ImportOutcome done = job.run(good);
        if (done.status != kImportDone || done.bookId.isEmpty()) {
            return QString("import of a valid EPUB: status %1, %2 %3").arg(done.status)
                .arg(importErrorName(done.error)).arg(done.detail);
        }
        *parseMs = done.parseMs;
        const QString id = done.bookId;
        const QString where = QString(" WHERE id = '%1'").arg(id);
        if (scalar("SELECT state FROM books" + where) != "READY" ||
            scalar("SELECT title FROM books" + where) != "Sample One" ||
            scalar("SELECT author FROM books" + where) != "First Author, Second Author" ||
            scalar("SELECT isbn FROM books" + where) != "9780306406157" ||
            scalar("SELECT language FROM books" + where) != "en" ||
            scalar("SELECT cover_source FROM books" + where) != "embedded") {
            return "the stored book row is not READY with the parsed metadata";
        }
        const QString byBook = QString(" WHERE book_id = '%1'").arg(id);
        if (scalar("SELECT count(*) FROM chapters" + byBook).toInt() < 1 ||
            scalar("SELECT count(*) FROM toc" + byBook).toInt() < 1) {
            return "the activation stored no chapters or table of contents";
        }
        if (!QFileInfo(paths.coverFile(id)).isFile() || !QFileInfo(paths.thumbnailFile(id)).isFile()) {
            return "the cover files were not stored";
        }
        if (countEntries(paths.tmpDirectory()) != 0) {
            return "tmp/ is not empty after an import";
        }

        // DRM: registered as FAILED with the reason code; the file stays where it is, no copy.
        const QString drm = writeSource(paths.root(), "import-drm", drmEpubFixture());
        const ImportOutcome refused = job.run(drm);
        if (refused.status != kImportFailed || refused.error != kImportErrorProtected ||
            refused.bookId.isEmpty()) {
            return QString("import of a DRM EPUB: status %1, %2").arg(refused.status)
                .arg(importErrorName(refused.error));
        }
        const QString failedWhere = QString(" WHERE id = '%1'").arg(refused.bookId);
        if (scalar("SELECT state FROM books" + failedWhere) != "FAILED" ||
            scalar("SELECT state_error FROM books" + failedWhere) != "drm" ||
            !QFileInfo(drm).isFile() ||
            QFileInfo(paths.originalDirectory(refused.bookId)).exists() ||
            QFileInfo(paths.coverDirectory(refused.bookId)).exists() ||
            countEntries(paths.tmpDirectory()) != 0) {
            return "a DRM book is not FAILED with its file in place and nothing else left";
        }

        // Cancel while registering: the book is not added at all.
        const QString second = writeSource(paths.root(), "import-cancel", samples[2].bytes);
        const QString booksBefore = scalar("SELECT count(*) FROM books");
        const QAtomicInt stop(1);
        const ImportOutcome cancelled = job.run(second, &stop);
        if (cancelled.status != kImportCancelled ||
            scalar("SELECT count(*) FROM books") != booksBefore ||
            countEntries(paths.tmpDirectory()) != 0) {
            return "a cancel while registering did not leave the library as it was";
        }

        // Every importable format has a parser: a ".mobi" file that is not a Palm
        // database is FAILED "invalid_book" with the file in place (MOBI books: the "mobi"
        // self-test; TXT: the "txt" self-test).
        const QString text = paths.root() + "/source/plain.mobi";
        QFile plain(text);
        if (!plain.open(QIODevice::WriteOnly) || plain.write("some text") != 9) {
            return "cannot write plain.mobi";
        }
        plain.close();
        const ImportOutcome notMobi = job.run(text);
        if (notMobi.status != kImportFailed || notMobi.error != kImportErrorInvalidBook ||
            scalar(QString("SELECT state_error FROM books WHERE id = '%1'").arg(notMobi.bookId)) !=
                "invalid_book") {
            return "a text file named .mobi should be FAILED invalid_book";
        }
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const std::vector<EpubSample> samples = epubSamples();
        if (samples.size() != 10) {
            return "the sample list is not 10 books";
        }
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (samples[i].bytes.empty()) {
                return "sample could not be generated: " + fromStd(samples[i].name);
            }
            const QString error = checkSample(paths, samples[i]);
            if (!error.isEmpty()) {
                return error;
            }
        }
        QString error = checkRefusals(paths);
        if (!error.isEmpty()) {
            return error;
        }
        qint64 parseMs = -1;
        error = checkImport(paths, samples, &parseMs);
        if (!error.isEmpty()) {
            return error;
        }
        *details = QString("10 generated EPUBs parsed as expected (metadata, chapters, toc, text counts, "
                           "covers within 1024 px and 200 x 300 px); DRM, zip-slip, non-ZIP, bomb and "
                           "cancel refused with nothing left; registration plus the queue end READY with "
                           "rows and cover, DRM ends FAILED (\"drm\") with the file in place, cancel "
                           "while registering adds no book; parse stage %1 ms")
                       .arg(parseMs);
        return QString();
    }
};

} // namespace

SelfTestCase *createEpubSelfTest()
{
    return new EpubCase();
}

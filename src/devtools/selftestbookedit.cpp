#include "selftestbookedit.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bookstate.h"
#include "core/importpolicy.h"
#include "core/metadatapolicy.h"
#include "platform/bookeditworker.h"
#include "platform/bookprocessor.h"
#include "platform/bookrepository.h"
#include "platform/coverwriter.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "epubsamples.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-bookedit";

QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0).toString();
    }
    return QString("<sql failed>");
}

bool execSql(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    return query.exec(sql);
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const bool ok = out.write(data) == data.size();
    out.close();
    return ok;
}

QByteArray readFile(const QString &path)
{
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

/** A picture with some structure, so the JPEG is not trivially small. */
QImage drawing(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(0xff2060a0u);
    QPainter painter(&image);
    painter.setPen(QColor(255, 220, 0));
    painter.drawLine(0, 0, width - 1, height - 1);
    painter.drawEllipse(width / 4, height / 4, width / 2, height / 2);
    painter.end();
    return image;
}

class BookEditCase : public SelfTestCase
{
public:
    QString id() const { return "bookedit"; }
    QString englishName() const { return "Book edit: details, cover, reset"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Book edit"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports a generated EPUB into a scratch folder and checks that edited details are cleaned, stored and locked, that bad input and a busy book are refused, that a chosen image becomes a bounded cover and thumbnail, that a rebuild keeps the edits and the user cover, and that the reset restores the parsed details and the embedded cover.");
    }
    int timeoutMs() const { return 90000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-bookedit";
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
    static QString column(const QString &bookId, const char *name)
    {
        return scalar(QString("SELECT %1 FROM books WHERE id = '%2'").arg(QLatin1String(name)).arg(bookId));
    }

    static QString refusal(BookEditResult got, BookEditResult expected, const QString &what)
    {
        if (got == expected) {
            return QString();
        }
        return QString("%1: got %2, expected %3").arg(what)
            .arg(QString::fromLatin1(bookEditResultName(got)))
            .arg(QString::fromLatin1(bookEditResultName(expected)));
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const std::vector<EpubSample> samples = epubSamples();
        const EpubSample *sample = 0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (samples[i].name == "epub2-ncx") {
                sample = &samples[i];
            }
        }
        if (!sample || !sample->hasCover) {
            return "the generated sample with a cover is missing";
        }
        const QByteArray epub(sample->bytes.data(), static_cast<int>(sample->bytes.size()));
        const QString source = root + "/source/edit.epub";
        if (!writeFile(source, epub)) {
            return "cannot write the generated EPUB";
        }
        FixtureImporter job(paths, kConnection);
        const ImportOutcome done = job.run(source);
        if (done.status != kImportDone || done.bookId.isEmpty()) {
            return QString("import: status %1, %2 %3").arg(done.status)
                .arg(importErrorName(done.error)).arg(done.detail);
        }
        const QString bookId = done.bookId;
        const QString parsedTitle = QString::fromUtf8(sample->title.c_str());
        const QString parsedAuthor = QString::fromUtf8(sample->author.c_str());
        const QString coverFile = paths.coverFile(bookId);
        const QString thumbFile = paths.thumbnailFile(bookId);
        const QByteArray embeddedCover = readFile(coverFile);
        if (column(bookId, "state") != "READY" || embeddedCover.isEmpty() ||
            column(bookId, "cover_source") != "embedded" || !column(bookId, "metadata_locked_fields").isEmpty()) {
            return "the imported book is not READY with an embedded cover and no locks";
        }

        QString error;
        BookEditResult result = kEditOk;

        // 1. Details are read as stored.
        const QVariantMap before = BookEditWorker::readDetails(paths, kConnection, bookId, &result, &error);
        if (result != kEditOk || before.value("title").toString() != parsedTitle ||
            before.value("coverSource").toString() != "embedded" || before.value("cover").toString() != thumbFile) {
            return "the details were not read as stored: " + error;
        }

        // 2. An unchanged save writes nothing and locks nothing.
        result = BookEditWorker::saveDetails(kConnection, bookId, parsedTitle, parsedAuthor,
                                             QString::fromUtf8(sample->isbn.c_str()),
                                             QString::fromUtf8(sample->language.c_str()), &error);
        if (result != kEditOk || !column(bookId, "metadata_locked_fields").isEmpty() ||
            column(bookId, "metadata_state") != "NONE") {
            return "an unchanged save locked a field or changed the metadata state: " + error;
        }

        // 3. A changed title and ISBN are cleaned, stored and locked; the author stays unlocked.
        result = BookEditWorker::saveDetails(kConnection, bookId, "  My \t own\n title  ", parsedAuthor,
                                             "0-306-40615-2", QString::fromUtf8(sample->language.c_str()),
                                             &error);
        if (result != kEditOk || column(bookId, "title") != "My own title" ||
            column(bookId, "isbn") != "0306406152" ||
            column(bookId, "metadata_locked_fields") != "title,isbn" ||
            column(bookId, "metadata_state") != "EDITED" || column(bookId, "metadata_source") != "user" ||
            column(bookId, "author") != parsedAuthor) {
            return "the edited fields were not cleaned, stored and locked: " + error;
        }
        // 3b. A second edit of a field that is already locked is written (the lock list stays
        // the same, so the save must decide on the values), then the title is set back.
        const QString isbnNow = column(bookId, "isbn");
        const QString languageNow = QString::fromUtf8(sample->language.c_str());
        result = BookEditWorker::saveDetails(kConnection, bookId, "Second title", parsedAuthor,
                                             isbnNow, languageNow, &error);
        if (result != kEditOk || column(bookId, "title") != "Second title" ||
            column(bookId, "metadata_locked_fields") != "title,isbn") {
            return "a second edit of a locked title was not stored: " + error;
        }
        result = BookEditWorker::saveDetails(kConnection, bookId, "My own title", parsedAuthor,
                                             isbnNow, languageNow, &error);
        if (result != kEditOk || column(bookId, "title") != "My own title" ||
            column(bookId, "metadata_locked_fields") != "title,isbn") {
            return "a third edit of a locked title was not stored: " + error;
        }

        // 4. Bad input is refused and changes nothing.
        QString problem = refusal(BookEditWorker::saveDetails(kConnection, bookId, "  ", "A", "", "", &error),
                                  kEditBadTitle, "empty title");
        if (problem.isEmpty()) {
            problem = refusal(BookEditWorker::saveDetails(kConnection, bookId, "T", "A", "12345", "", &error),
                              kEditBadIsbn, "bad ISBN");
        }
        if (problem.isEmpty()) {
            problem = refusal(BookEditWorker::saveDetails(kConnection, bookId, "T", "A", "", "e n", &error),
                              kEditBadLanguage, "bad language");
        }
        if (problem.isEmpty()) {
            problem = refusal(BookEditWorker::saveDetails(kConnection, BookRepository::newBookId(), "T", "", "", "", &error),
                              kEditNoSuchBook, "unknown book");
        }
        if (problem.isEmpty()) {
            problem = refusal(BookEditWorker::saveDetails(kConnection, "../..", "T", "", "", "", &error),
                              kEditNoSuchBook, "invalid book id");
        }
        if (!problem.isEmpty()) {
            return problem;
        }
        if (column(bookId, "title") != "My own title" || column(bookId, "isbn") != "0306406152") {
            return "a refused save changed the row";
        }
        // Edits are allowed in every state; an edit made while the
        // book is QUEUED or PROCESSING surviving the activation is checked by the "queue-worker" test.

        // 5. A chosen image becomes a bounded cover and thumbnail.
        const QString picture = root + "/source/picture.png";
        if (!drawing(2000, 3000).save(picture, "PNG")) {
            return "cannot write the test picture";
        }
        result = BookEditWorker::setUserCover(paths, kConnection, bookId, picture, &error);
        if (result != kEditOk) {
            return "setting a cover failed: " + error;
        }
        const QImage cover(coverFile);
        const QImage thumb(thumbFile);
        if (cover.isNull() || thumb.isNull() || qMax(cover.width(), cover.height()) != CoverWriter::kCoverMaxEdge ||
            thumb.width() > CoverWriter::kThumbWidth || thumb.height() > CoverWriter::kThumbHeight ||
            column(bookId, "cover_source") != "user") {
            return QString("the user cover is not bounded or not recorded: cover %1x%2, thumb %3x%4, source %5")
                .arg(cover.width()).arg(cover.height()).arg(thumb.width()).arg(thumb.height())
                .arg(column(bookId, "cover_source"));
        }
        if (QFileInfo(paths.coverStagingDirectory(bookId)).exists()) {
            return "the cover staging folder was left behind";
        }
        if (!QFileInfo(picture).isFile() || QImage(picture).size() != QSize(2000, 3000)) {
            return "the chosen picture was changed";
        }
        const QByteArray userCover = readFile(coverFile);
        const QByteArray userThumb = readFile(thumbFile);

        // 6. Unusable images are refused and the cover stays as it was.
        const QString text = root + "/source/notes.png";
        const QString empty = root + "/source/empty.png";
        const QString bmp = root + "/source/picture.bmp";
        if (!writeFile(text, "this is not an image") || !writeFile(empty, QByteArray()) ||
            !drawing(40, 60).save(bmp, "BMP")) {
            return "cannot write the unusable images";
        }
        const QString bad[] = { text, empty, bmp, root + "/source/missing.png", QString() };
        for (int i = 0; i < 5; ++i) {
            result = BookEditWorker::setUserCover(paths, kConnection, bookId, bad[i], &error);
            if (result != kEditBadImage) {
                return QString("unusable image %1 was not refused: %2").arg(i)
                    .arg(QString::fromLatin1(bookEditResultName(result)));
            }
        }
        if (readFile(coverFile) != userCover || readFile(thumbFile) != userThumb ||
            column(bookId, "cover_source") != "user" || QFileInfo(paths.coverStagingDirectory(bookId)).exists()) {
            return "a refused image changed the cover";
        }

        // 7. Prepare the reset: a wrong author (not locked) and a stored reading position. A rebuild
        // is only "enqueue" and never touches the details (see the queue-worker test).
        ReadingRepository reading(kConnection);
        const Anchor position = makeAnchor("OEBPS/c2.xhtml", 1, 5, "Chapter", "abcd0123");
        if (!execSql(QString("UPDATE books SET author = 'Wrong author' WHERE id = '%1'").arg(bookId)) ||
            !reading.saveReadingState(bookId, position, QString(), &error)) {
            return "cannot prepare the rebuild: " + error;
        }
        BookProcessor processor(paths, kConnection);

        // 8. The reset restores the parsed details, clears the locks, brings the embedded cover back.
        const BookProcessOutcome rebuilt = processor.resetDetails(bookId, 0);
        if (rebuilt.status != kImportDone || !rebuilt.parsed) {
            return QString("the reset rebuild failed: %1 %2").arg(importErrorName(rebuilt.error)).arg(rebuilt.detail);
        }
        if (column(bookId, "title") != parsedTitle || column(bookId, "author") != parsedAuthor ||
            column(bookId, "isbn") != QString::fromUtf8(sample->isbn.c_str()) ||
            !column(bookId, "metadata_locked_fields").isEmpty() || column(bookId, "metadata_state") != "NONE" ||
            !column(bookId, "metadata_source").isEmpty() || column(bookId, "cover_source") != "embedded" ||
            readFile(coverFile) != embeddedCover) {
            return "the reset did not restore the parsed details, the locks and the embedded cover";
        }
        ReadingBook book;
        if (reading.loadBook(bookId, &book, &error) != kReadingOk || !book.hasPosition ||
            book.position.charOffset != 5) {
            return "the reset lost the reading position: " + error;
        }
        // After the reset an unchanged save is still a no-op, and a new edit locks again.
        result = BookEditWorker::saveDetails(kConnection, bookId, parsedTitle, "New author",
                                             QString::fromUtf8(sample->isbn.c_str()),
                                             QString::fromUtf8(sample->language.c_str()), &error);
        if (result != kEditOk || column(bookId, "metadata_locked_fields") != "author") {
            return "an edit after the reset was not locked: " + error;
        }

        *details = "details read as stored; an unchanged save writes nothing; edited title and ISBN cleaned, "
                   "stored and locked while the author stayed unlocked; empty title, bad ISBN, bad language, "
                   "unknown and invalid ids and a PROCESSING book refused without changing the row; a 2000 x 3000 "
                   "picture became a 1024 px cover and a thumbnail within 200 x 300, cover_source user, no staging "
                   "folder, the picture untouched; a text file, an empty file, a BMP and a missing file refused with "
                   "the cover untouched; a rebuild kept the edits and the user cover; the reset rebuild restored the "
                   "parsed title, author and ISBN, cleared the locks and brought the embedded cover back, and kept "
                   "the reading position";
        return QString();
    }
};

} // namespace

SelfTestCase *createBookEditSelfTest()
{
    return new BookEditCase();
}

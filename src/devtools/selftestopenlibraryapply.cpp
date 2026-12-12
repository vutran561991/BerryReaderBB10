#include "selftestopenlibrary.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtGui/QImage>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>
#include <vector>

#include "core/importpolicy.h"
#include "core/jsonvalue.h"
#include "core/metadatamerge.h"
#include "core/openlibrary.h"
#include "epubsamples.h"
#include "platform/bookeditworker.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-olapply";

QString column(const QString &bookId, const char *name)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(QString("SELECT %1 FROM books WHERE id = '%2'").arg(QLatin1String(name)).arg(bookId)) &&
        query.next()) {
        return query.value(0).toString();
    }
    return QString("<sql failed>");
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

/** A canned edition record, as https://openlibrary.org/isbn/<isbn>.json answers. */
const char *const kEdition =
    "{\"title\": \"  Proposed \\t Title \", \"key\": \"/books/OL1M\","
    " \"isbn_13\": [\"978-0-306-40615-7\"], \"languages\": [{\"key\": \"/languages/vie\"}],"
    " \"covers\": [42], \"publish_date\": \"2001\"}";

class ApplyCase : public SelfTestCase
{
public:
    QString id() const { return "openlibrary-apply"; }
    QString englishName() const { return "Open Library apply (no network)"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Open Library apply"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports a generated EPUB into a scratch folder and stores chosen fields of a canned Open Library record: only chosen fields change, locked fields are not pre-selected, bad values are refused, and the cover is kept as an Open Library cover.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-olapply";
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
            return SelfTestOutcome(kStatusFail, error);
        }
        return SelfTestOutcome(kStatusPass, details);
    }

private:
    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const std::vector<EpubSample> samples = epubSamples();
        const EpubSample *sample = 0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            // A sample without an ISBN, so the first edit locks only the title (device fix
            // 2026-12-01: "epub2-ncx" has an ISBN, and saving "" for it locked "isbn" too).
            if (samples[i].name == "no-toc") {
                sample = &samples[i];
            }
        }
        if (!sample) {
            return "the generated sample is missing";
        }
        const QString source = root + "/source/ol.epub";
        if (!writeFile(source, QByteArray(sample->bytes.data(), static_cast<int>(sample->bytes.size())))) {
            return "cannot write the generated EPUB";
        }
        FixtureImporter job(paths, kConnection);
        const ImportOutcome imported = job.run(source);
        if (imported.status != kImportDone || imported.bookId.isEmpty()) {
            return QString("import failed: %1").arg(imported.detail);
        }
        const QString bookId = imported.bookId;
        const QString author = QString::fromUtf8(sample->author.c_str());
        QString error;

        // The user edits the title first: it is locked.
        BookEditResult result = BookEditWorker::saveDetails(kConnection, bookId, "Mine", author, "",
                                                            QString::fromUtf8(sample->language.c_str()),
                                                            &error);
        if (result != kEditOk || column(bookId, "metadata_locked_fields") != "title") {
            return "setup: the edited title was not locked (locked: \"" +
                   column(bookId, "metadata_locked_fields") + "\"): " + error;
        }

        JsonValue record;
        MetadataCandidate candidate;
        if (parseJson(kEdition, JsonLimits(), &record) != kJsonOk ||
            !mapEditionRecord(record, std::string(), &candidate)) {
            return "the canned edition record was not mapped";
        }

        // Preview: the locked title is shown but not pre-selected; the ISBN and language are.
        EditableFields stored;
        stored.title = "Mine";
        stored.author = sample->author;
        stored.language = sample->language;
        FieldProposal rows[kMetadataFieldCount];
        proposeFields(stored, "title", candidate.fields, rows);
        if (!rows[kMetadataTitle].locked || rows[kMetadataTitle].suggested || !rows[kMetadataTitle].available ||
            !rows[kMetadataIsbn].suggested || rows[kMetadataAuthor].available) {
            return "the preview rows are wrong (locked title pre-selected, or ISBN not proposed)";
        }

        // Apply ISBN and language only: the title stays, the values are cleaned, the state is FETCHED.
        result = BookEditWorker::applyFetchedDetails(kConnection, bookId, candidate.fields,
                                                     fieldBit(kMetadataIsbn) | fieldBit(kMetadataLanguage),
                                                     &error);
        if (result != kEditOk || column(bookId, "title") != "Mine" ||
            column(bookId, "isbn") != "9780306406157" || column(bookId, "language") != "vi" ||
            column(bookId, "metadata_state") != "FETCHED" ||
            column(bookId, "metadata_source") != "openlibrary" ||
            !column(bookId, "metadata_locked_fields").contains("isbn")) {
            return "applying ISBN and language failed or touched the title: " + error;
        }
        const QString locksAfterApply = column(bookId, "metadata_locked_fields");

        // An unchanged Save of the edit page afterwards writes nothing (carry-over #5).
        result = BookEditWorker::saveDetails(kConnection, bookId, column(bookId, "title"),
                                             column(bookId, "author"), column(bookId, "isbn"),
                                             column(bookId, "language"), &error);
        if (result != kEditOk || column(bookId, "metadata_state") != "FETCHED" ||
            column(bookId, "metadata_locked_fields") != locksAfterApply) {
            return "an unchanged Save after the apply wrote or locked something: " + error;
        }

        // A chosen invalid value is refused and nothing is written.
        EditableFields bad = candidate.fields;
        bad.isbn = "12345";
        result = BookEditWorker::applyFetchedDetails(kConnection, bookId, bad,
                                                     fieldBit(kMetadataIsbn) | fieldBit(kMetadataTitle), &error);
        if (result != kEditBadIsbn || column(bookId, "isbn") != "9780306406157" || column(bookId, "title") != "Mine") {
            return "a bad chosen ISBN was not refused, or the row changed";
        }

        // The locked title changes when the user explicitly picks it; the value is cleaned.
        result = BookEditWorker::applyFetchedDetails(kConnection, bookId, candidate.fields,
                                                     fieldBit(kMetadataTitle), &error);
        if (result != kEditOk || column(bookId, "title") != "Proposed Title") {
            return "the explicitly chosen locked title was not stored: " + error;
        }

        // The cover goes through the user-cover path and is kept as an Open Library cover.
        QImage image(600, 900, QImage::Format_RGB32);
        image.fill(0xff336699u);
        const QString picture = root + "/download/cover.jpg";
        if (!QDir().mkpath(root + "/download") || !image.save(picture, "JPEG", 85)) {
            return "cannot write the test cover";
        }
        result = BookEditWorker::setUserCover(paths, kConnection, bookId, picture, &error, "openlibrary");
        if (result != kEditOk || column(bookId, "cover_source") != "openlibrary" ||
            !QFileInfo(paths.thumbnailFile(bookId)).isFile()) {
            return "the Open Library cover was not stored: " + error;
        }

        *details = "the locked title was shown but not pre-selected; ISBN and language were stored cleaned with "
                   "metadata_state FETCHED and source openlibrary while the title stayed; an unchanged Save then "
                   "wrote nothing; a bad chosen ISBN was refused without a write; the explicitly chosen locked "
                   "title was stored; a cover was stored with cover_source openlibrary";
        return QString();
    }
};

} // namespace

SelfTestCase *createOpenLibraryApplySelfTest()
{
    return new ApplyCase();
}

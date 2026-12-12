#include "selftestzip.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>

#include <string>
#include <vector>

#include "core/zipfixture.h"
#include "core/zippolicy.h"
#include "debuglog.h"
#include "platform/bookextractor.h"
#include "platform/bookrepository.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

/** Chapters in the timed sample: 40 x 48 KB, about 1.9 MB of XHTML. */
const int kPerfChapters = 40;
const int kPerfChapterBytes = 48 * 1024;

QString describe(const BookExtractOutcome &outcome)
{
    return QString("error %1, %2").arg(zipErrorName(outcome.error)).arg(outcome.detail);
}

/** A synthetic EPUB for the timing: text written for the test, no book content. */
std::string perfEpub()
{
    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry mimetype("mimetype", "application/epub+zip");
    mimetype.deflate = false;
    entries.push_back(mimetype);
    for (int c = 0; c < kPerfChapters; ++c) {
        std::string body = "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>";
        int sentence = 0;
        while (static_cast<int>(body.size()) < kPerfChapterBytes) {
            const QString line = QString::fromUtf8("<p>Sentence %1 of chapter %2, written for "
                                                   "the BerryReader timing sample: tiếng Việt.</p>\n")
                                     .arg(++sentence).arg(c);
            body += line.toUtf8().constData();
        }
        body += "</body></html>\n";
        entries.push_back(ZipFixtureEntry(
            QString("OEBPS/c%1.xhtml").arg(c).toLatin1().constData(), body));
    }
    return buildZipFixture(entries);
}

class ZipCase : public SelfTestCase
{
public:
    QString id() const { return "zip"; }
    QString englishName() const { return "Safe ZIP: EPUB samples, zip-slip, bomb, huge entry, DRM"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Safe ZIP"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Extracts generated EPUB samples and checks that unsafe, oversized and DRM archives are refused.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-zip";
        ImportJob::removeTree(root);
        QString details;
        const QString error = run(root, &details);
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, details);
    }

private:
    /** Writes `bytes` to source/<name>.epub and returns the path, or empty on error. */
    static QString writeFixture(const QString &root, const QString &name, const std::string &bytes)
    {
        const QString path = root + "/source/" + name + ".epub";
        QFile file(path);
        if (!QDir().mkpath(root + "/source") ||
            !file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            file.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
                static_cast<qint64>(bytes.size())) {
            return QString();
        }
        return path;
    }

    /** Extracts one fixture that must be accepted and checks the listed files exist. */
    static QString expectAccepted(const StoragePaths &paths, const QString &name,
                                  const std::string &bytes, const QStringList &files,
                                  BookExtractOutcome *outcome)
    {
        const QString source = writeFixture(paths.root(), name, bytes);
        if (source.isEmpty()) {
            return "cannot write fixture " + name;
        }
        *outcome = BookExtractor(paths).extractEpub(source, BookRepository::newBookId(), 0);
        if (outcome->error != kZipOk || outcome->directory.isEmpty()) {
            return name + " refused: " + describe(*outcome);
        }
        for (int i = 0; i < files.size(); ++i) {
            if (!QFileInfo(outcome->directory + "/" + files.at(i)).isFile()) {
                return name + ": missing " + files.at(i);
            }
        }
        return QString();
    }

    /** Extracts one fixture that must be refused with `expected` and leave no folder. */
    static QString expectRefused(const StoragePaths &paths, const QString &name,
                                 const std::string &bytes, ZipError expected,
                                 const QAtomicInt *cancel)
    {
        const QString source = writeFixture(paths.root(), name, bytes);
        if (source.isEmpty()) {
            return "cannot write fixture " + name;
        }
        const QString bookId = BookRepository::newBookId();
        const BookExtractOutcome outcome = BookExtractor(paths).extractEpub(source, bookId, cancel);
        if (outcome.error != expected) {
            return QString("%1: expected %2, got %3").arg(name).arg(zipErrorName(expected))
                .arg(describe(outcome));
        }
        if (QFileInfo(paths.extractDirectory(bookId)).exists()) {
            return name + ": the output folder was not removed";
        }
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        BookExtractOutcome epub2;
        QString error = expectAccepted(paths, "epub2", epub2Fixture(),
            QStringList() << "mimetype" << "META-INF/container.xml" << "OEBPS/content.opf"
                          << "OEBPS/toc.ncx" << "OEBPS/chapter1.xhtml" << "OEBPS/style.css",
            &epub2);
        if (!error.isEmpty()) {
            return error;
        }
        BookExtractOutcome epub3;
        error = expectAccepted(paths, "epub3", epub3Fixture(),
            QStringList() << "EPUB/package.opf" << "EPUB/nav.xhtml" << "EPUB/text/ch1.xhtml",
            &epub3);
        if (!error.isEmpty()) {
            return error;
        }
        QFile chapter(epub3.directory + "/EPUB/text/ch1.xhtml");
        if (!chapter.open(QIODevice::ReadOnly) ||
            !QString::fromUtf8(chapter.readAll()).contains(QString::fromUtf8("tiếng Việt"))) {
            return "epub3: chapter text differs after extraction";
        }
        chapter.close();
        BookExtractOutcome fonts;
        error = expectAccepted(paths, "fonts", fontObfuscatedEpubFixture(),
            QStringList() << "META-INF/encryption.xml" << "EPUB/fonts/a.otf", &fonts);
        if (!error.isEmpty()) {
            return error;
        }

        const QAtomicInt stop(1);
        struct Refusal { const char *name; std::string bytes; ZipError error; const QAtomicInt *cancel; };
        const Refusal refusals[] = {
            { "drm", drmEpubFixture(), kZipErrorDrm, 0 },
            { "zip-slip", zipSlipFixture(), kZipErrorUnsafePath, 0 },
            { "absolute", absolutePathFixture(), kZipErrorUnsafePath, 0 },
            { "bomb", zipBombFixture(), kZipErrorRatio, 0 },
            { "huge", hugeEntryFixture(), kZipErrorEntryTooLarge, 0 },
            { "lying-header", lyingHeaderFixture(), kZipErrorCorrupt, 0 },
            { "corrupt-mid-way", corruptSecondEntryFixture(), kZipErrorCorrupt, 0 },
            { "cancel", epub2Fixture(), kZipErrorCancelled, &stop }
        };
        for (std::size_t i = 0; i < sizeof(refusals) / sizeof(refusals[0]); ++i) {
            error = expectRefused(paths, refusals[i].name, refusals[i].bytes, refusals[i].error,
                                  refusals[i].cancel);
            if (!error.isEmpty()) {
                return error;
            }
        }

        // Timing (phase P0): a ~1.9 MB sample, logged as "[perf] import.extract ms=<n>".
        const QString perfSource = writeFixture(root, "perf", perfEpub());
        if (perfSource.isEmpty()) {
            return "cannot write the timing sample";
        }
        BookExtractOutcome timed;
        {
            PerfTimer timer("import.extract");
            timed = BookExtractor(paths).extractEpub(perfSource, BookRepository::newBookId(), 0);
        }
        if (timed.error != kZipOk || timed.files != kPerfChapters + 1) {
            return "timing sample: " + describe(timed);
        }

        *details = QString("EPUB 2 (%1 files), EPUB 3 (%2 files), font obfuscation accepted; "
                           "DRM, zip-slip, absolute, bomb, huge entry, lying header, corrupt "
                           "mid-way and cancel refused with no output left; timing sample "
                           "%3 KB in %4 ms")
                       .arg(epub2.files).arg(epub3.files).arg(timed.bytes / 1024)
                       .arg(timed.extractMs);
        return QString();
    }
};

} // namespace

SelfTestCase *createZipSelfTest()
{
    return new ZipCase();
}

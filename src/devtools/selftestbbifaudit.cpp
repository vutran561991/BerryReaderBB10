// Device self-test "bbif-untrusted". Debug builds only (BR_DEVTOOLS).
#include "selftestbbifaudit.h"

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <unistd.h>
#include <cstdio>
#include <string>
#include <vector>

#include "core/zipfixture.h"
#include "epubsamples.h"
#include "platform/bbifaudit.h"
#include "platform/bbifintegrity.h"
#include "platform/bbifprep.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/jobrepository.h"
#include "platform/librarysourcemanager.h"
#include "platform/libraryvolumes.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-audit";

/** A small EPUB with three chapters and two images, so the generation has resources/. */
std::string auditEpub()
{
    std::vector<ZipFixtureEntry> files;
    ZipFixtureEntry mime("mimetype", "application/epub+zip");
    mime.deflate = false;
    files.push_back(mime);
    files.push_back(ZipFixtureEntry("META-INF/container.xml",
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>"));
    std::string items;
    std::string spine;
    for (int c = 0; c < 3; ++c) {
        char id[16];
        std::sprintf(id, "c%d", c);
        items += std::string("<item id=\"") + id + "\" href=\"" + id +
                 ".xhtml\" media-type=\"application/xhtml+xml\"/>";
        spine += std::string("<itemref idref=\"") + id + "\"/>";
    }
    items += "<item id=\"i0\" href=\"images/p0.png\" media-type=\"image/png\"/>"
             "<item id=\"i1\" href=\"images/p1.png\" media-type=\"image/png\"/>";
    files.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Audit test</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>en</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000042</dc:identifier></metadata>"
        "<manifest>" + items + "</manifest><spine>" + spine + "</spine></package>"));
    files.push_back(ZipFixtureEntry("OEBPS/images/p0.png", drawnImage("PNG", 120, 90)));
    files.push_back(ZipFixtureEntry("OEBPS/images/p1.png", drawnImage("PNG", 160, 120)));
    for (int c = 0; c < 3; ++c) {
        char name[32];
        std::sprintf(name, "OEBPS/c%d.xhtml", c);
        std::string body = "<html><body><h1>Chapter</h1>";
        for (int p = 0; p < 40; ++p) {
            body += "<p>The quick brown fox jumps over the lazy dog, again and again.</p>";
        }
        if (c < 2) {
            char img[64];
            std::sprintf(img, "<p><img src=\"images/p%d.png\" alt=\"x\"/></p>", c);
            body += img;
        }
        body += "</body></html>";
        files.push_back(ZipFixtureEntry(name, body));
    }
    return buildZipFixture(files);
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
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

/** Flips one byte in the middle of a file (the smallest tamper there is). */
bool flipByte(const QString &path)
{
    QByteArray data = readFile(path);
    if (data.isEmpty()) {
        return false;
    }
    const int at = data.size() / 2;
    data[at] = static_cast<char>(data[at] ^ 0x01);
    return writeFile(path, data);
}

bool copyTree(const QString &from, const QString &to)
{
    if (!QDir().mkpath(to)) {
        return false;
    }
    const QFileInfoList entries = QDir(from).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (int i = 0; i < entries.size(); ++i) {
        const QString target = to + "/" + entries.at(i).fileName();
        if (entries.at(i).isSymLink() ||
            (entries.at(i).isDir() ? !copyTree(entries.at(i).absoluteFilePath(), target)
                                   : !QFile::copy(entries.at(i).absoluteFilePath(), target))) {
            return false;
        }
    }
    return true;
}

/** One tamper: how to damage the generation and what the audit must say. */
struct Case {
    const char *name;
    BbifError expected;
    const char *which;      ///< Implicated file; empty = not checked.
    bool full;              ///< Audit mode that must catch it.
};

class Fixture
{
public:
    Fixture(const StoragePaths &paths, const QString &bookId, const QString &gen, const QString &root)
        : paths(paths), bookId(bookId), gen(gen), root(root) {}

    QString genDir() const { return paths.optimizedGenerationDirectory(bookId, gen); }
    QString file(const char *name) const { return genDir() + "/" + name; }

    /** The first file of resources/ (the builder names them i0000.png ...). */
    QString firstResource() const
    {
        const QStringList names = QDir(genDir() + "/resources").entryList(QDir::Files, QDir::Name);
        return names.isEmpty() ? QString() : genDir() + "/resources/" + names.first();
    }

    StoragePaths paths;
    QString bookId;
    QString gen;
    QString root;
};

/** Applies tamper `index`; returns false when it cannot be applied here (a symlink on FAT). */
bool tamper(const Fixture &f, int index, bool *skipped, QString *why)
{
    *skipped = false;
    const QString outside = f.root + "/outside/sentinel.txt";
    switch (index) {
    case 0: return flipByte(f.file("manifest.json"));
    case 1: return flipByte(f.file("content.idx"));
    case 2: return flipByte(f.file("styles.bin"));
    case 3: return flipByte(f.file("toc.json"));
    case 4: return flipByte(f.file("content.bin"));
    case 5: {   // a symlink in resources/ pointing outside the BBIF folder
        const QString res = f.firstResource();
        if (!QFile::remove(res) ||
            ::symlink(outside.toLocal8Bit().constData(), res.toLocal8Bit().constData()) != 0) {
            *skipped = true;
            *why = "this file system cannot hold a symlink";
            return true;
        }
        return true;
    }
    case 6: {   // an oversized resource (over the 32 MiB cap)
        QFile big(f.firstResource());
        return big.open(QIODevice::ReadWrite) && big.resize(33LL * 1024 * 1024);
    }
    case 7: {   // a swapped image: another valid PNG with other dimensions
        const std::string png = drawnImage("PNG", 33, 44);
        return !png.empty() &&
               writeFile(f.firstResource(), QByteArray(png.data(), static_cast<int>(png.size())));
    }
    case 8: return writeFile(f.genDir() + "/resources/extra.png", "x");
    case 9: return QFile::remove(f.firstResource());
    case 10: return writeFile(f.genDir() + "/evil.bin", "x");
    case 11: return QFile::remove(f.file("toc.json"));
    case 12: {  // the generation folder replaced by a symlink to a copy elsewhere
        const QString moved = f.root + "/outside/moved-generation";
        if (!QDir().mkpath(f.root + "/outside") || !copyTree(f.genDir(), moved) ||
            !ImportJob::removeTree(f.genDir())) {
            return false;
        }
        if (::symlink(moved.toLocal8Bit().constData(), f.genDir().toLocal8Bit().constData()) != 0) {
            *skipped = true;
            *why = "this file system cannot hold a symlink";
        }
        return true;
    }
    }
    return false;
}

const Case kCases[] = {
    { "manifest.json changed", kBbifDigestMismatch, "manifest", false },
    { "content.idx changed", kBbifDigestMismatch, "index", false },
    { "styles.bin changed", kBbifDigestMismatch, "styles", false },
    { "toc.json changed", kBbifDigestMismatch, "toc", false },
    { "content.bin chunk changed", kBbifStructureInvalid, "crc", true },
    { "symlink in resources/", kBbifSymlink, "walk", false },
    { "oversized resource", kBbifFileTooLarge, "walk", false },
    { "swapped image", kBbifResourceMismatch, "resources", false },
    { "extra resource file", kBbifResourceMismatch, "resources", false },
    { "deleted resource file", kBbifResourceMismatch, "resources", false },
    { "unexpected top-level file", kBbifUnexpectedName, "walk", false },
    { "toc.json deleted", kBbifMissingFile, "walk", false },
    { "generation folder is a symlink", kBbifSymlink, "walk", false }
};

#define EXPECT(cond, message) \
    do { if (!(cond)) { return QString(message); } } while (0)

QString runAudit(const QString &root, QStringList *lines)
{
    const StoragePaths paths(root);
    QStringList internalRoots, sdRoots;
    internalRoots << root << QFileInfo(root).canonicalFilePath();
    const LibraryVolumes volumes(internalRoots, sdRoots);
    const QString source = root + "/books/audit.epub";
    const std::string epub = auditEpub();
    EXPECT(writeFile(source, QByteArray(epub.data(), static_cast<int>(epub.size()))), "cannot write the scratch book");
    EXPECT(writeFile(root + "/outside/sentinel.txt", "sentinel"), "cannot write the sentinel");
    const QByteArray sentinel = readFile(root + "/outside/sentinel.txt");

    LibrarySourceManager manager(paths, kConnection, volumes);
    const AddBookOutcome added = manager.addBookFile(source, 0, 0);
    EXPECT(added.status == kSourceAdded && added.registration.status == kRegisteredNew, "the book was not registered");
    const QString bookId = added.registration.bookId;
    BookRepository books(kConnection);
    JobRepository jobs(kConnection);
    QString error;

    // Build the generation through the real preparation service (audit, digests and activation).
    const BbifPrepOutcome built = BbifPreparationService(paths, kConnection).ensurePrepared(bookId, 0);
    EXPECT(built.ready && built.rebuilt && !built.generation.isEmpty(), "the generation was not built");
    Fixture f(paths, bookId, built.generation, root);
    EXPECT(!f.firstResource().isEmpty(), "the generation has no resource to tamper with");
    BbifIntegrity integrity(paths, kConnection);

    BbifIntegrityResult base = integrity.check(bookId, true);
    EXPECT(base.verdict == kIntegrityTrusted, QString("the untouched generation was not trusted: ") + base.detail);
    lines->append(QString("baseline: trusted by the full audit in %1 ms, %2 bytes").arg(base.audit.ms).arg(base.audit.totalBytes));

    const QString backup = root + "/backup";
    EXPECT(copyTree(f.genDir(), backup), "cannot back up the generation");
    BookDigests stored;
    bool found = false;
    EXPECT(books.findDigests(bookId, &found, &stored, &error) && found, "digests not stored by the activation");

    int exercised = 0;
    for (int i = 0; i < int(sizeof(kCases) / sizeof(kCases[0])); ++i) {
        const Case &c = kCases[i];
        bool skipped = false;
        QString why;
        if (!tamper(f, i, &skipped, &why)) {
            return QString("cannot apply the tamper '%1'").arg(c.name);
        }
        if (skipped) {
            lines->append(QString("'%1': skipped, %2").arg(c.name, why));
        } else {
            ++exercised;
            if (c.full) {
                // content.bin is read only by the full audit: say what the quick one concludes.
                BbifDigests storedCore;
                storedCore.manifest = stored.manifest.toStdString();
                storedCore.index = stored.index.toStdString();
                storedCore.styles = stored.styles.toStdString();
                storedCore.toc = stored.toc.toStdString();
                const BbifAuditResult quick = BbifFolderAudit(paths).audit(bookId, f.gen, storedCore,
                                                                           kBbifAuditQuick, 0);
                lines->append(QString("'%1': the quick audit says %2 (it does not read content.bin)")
                                  .arg(c.name, QLatin1String(bbifErrorName(quick.error))));
            }
            const BbifIntegrityResult r = integrity.check(bookId, c.full);
            EXPECT(r.verdict == kIntegrityCorrupt, QString("'%1' was not refused (%2)").arg(c.name, r.detail));
            EXPECT(r.audit.error == c.expected, QString("'%1': error %2, expected %3").arg(c.name,
                       QLatin1String(bbifErrorName(r.audit.error)), QLatin1String(bbifErrorName(c.expected))));
            EXPECT(r.queued, QString("'%1': the book was not queued for a rebuild").arg(c.name));
            BookRecord rec;
            JobRow job;
            bool jobFound = false;
            EXPECT(books.findById(bookId, &found, &rec, &error) && found && rec.state == kBookQueued &&
                   rec.stateError == QString("bbif_") + QLatin1String(bbifErrorName(c.expected)),
                   QString("'%1': state or error code of the book is wrong").arg(c.name));
            EXPECT(jobs.findByBook(bookId, &jobFound, &job, &error) && jobFound && job.state == kBookQueued,
                   QString("'%1': no queued job row").arg(c.name));
            lines->append(QString("'%1': refused as %2 (%3), book QUEUED with a job, %4 ms")
                              .arg(c.name, QLatin1String(bbifErrorName(r.audit.error)), r.audit.which).arg(r.audit.ms));
        }
        // Nothing outside the BBIF folder may have been touched, and the sentinel is still there.
        EXPECT(readFile(root + "/outside/sentinel.txt") == sentinel, "the file outside the BBIF folder changed");
        // Put everything back for the next case.
        QFile::remove(f.genDir());                      // a symlink at the generation path
        ImportJob::removeTree(f.genDir());
        EXPECT(copyTree(backup, f.genDir()), "cannot restore the generation");
        ImportJob::removeTree(root + "/outside/moved-generation");
        EXPECT(books.updateState(bookId, kBookReady, QString(), 100, &error) &&
               jobs.deleteByBook(bookId, &error), "cannot reset the book for the next case");
    }

    // A missing or empty stored digest never passes.
    EXPECT(books.updateDigests(bookId, BookDigests(), &error), "cannot clear the stored digests");
    const BbifIntegrityResult none = integrity.check(bookId, false);
    EXPECT(none.verdict == kIntegrityCorrupt && none.audit.error == kBbifDigestInvalid && none.queued,
           "a book without stored digests was trusted");
    lines->append("no stored digest: refused as digest_invalid, book QUEUED");
    EXPECT(books.updateDigests(bookId, stored, &error) && books.updateState(bookId, kBookReady, QString(), 100, &error) &&
           jobs.deleteByBook(bookId, &error), "cannot restore the digests");
    EXPECT(integrity.check(bookId, true).verdict == kIntegrityTrusted, "the restored generation is not trusted again");
    lines->append(QString("%1 tamper cases exercised of %2; the restored generation is trusted again")
                      .arg(exercised).arg(int(sizeof(kCases) / sizeof(kCases[0]))));
    return QString();
}

class BbifUntrustedCase : public SelfTestCase
{
public:
    QString id() const { return "bbif-untrusted"; }
    QString englishName() const { return "Untrusted BBIF: tamper cases end in corrupt and a queued rebuild"; }
    QString title() const { return "Untrusted BBIF"; }
    QString hint() const
    {
        return "Builds one BBIF generation from a generated EPUB in a scratch tree and tampers with it "
               "(each digested file, a content chunk, symlinks, an oversized, swapped, extra or deleted "
               "resource, unexpected and missing files, missing digests). Each case must be refused, "
               "the book queued for a rebuild, and nothing outside the BBIF folder touched.";
    }
    int timeoutMs() const { return 180000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-audit";
        ImportJob::removeTree(root);
        QStringList lines;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = runAudit(root, &lines);
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, lines.join("; ") + "; FAILED: " + error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, lines.join("; "));
    }
};

} // namespace

SelfTestCase *createBbifUntrustedSelfTest()
{
    return new BbifUntrustedCase;
}

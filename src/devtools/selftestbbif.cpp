#include "selftestbbif.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/importpolicy.h"
#include "core/mobifixture.h"
#include "core/zipfixture.h"
#include "platform/bbifbuilder.h"
#include "platform/bbifprep.h"
#include "platform/bbifstore.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/databaseschema.h"
#include "platform/faultinject.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestbbiflinks.h"
#include "selftestbbifstyle.h"
#include "selftestbooksearch.h"
#include "epubsamples.h"
#include "selftestcase.h"
#include "selftestfixture.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-bbif";

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QByteArray fileBytes(const QString &path)
{
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

bool writeFile(const QString &path, const std::string &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 want = static_cast<qint64>(data.size());
    const bool ok = out.write(data.data(), want) == want;
    out.close();
    return ok;
}

std::string sampleBbifEpub()
{
    std::vector<ZipFixtureEntry> files;
    ZipFixtureEntry mime("mimetype", "application/epub+zip");
    mime.deflate = false;
    files.push_back(mime);
    files.push_back(ZipFixtureEntry("META-INF/container.xml",
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>"));
    files.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>BBIF EPUB</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>vi</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000088</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/></manifest>"
        "<spine toc=\"ncx\"><itemref idref=\"c1\"/></spine></package>"));
    files.push_back(ZipFixtureEntry("OEBPS/toc.ncx",
        "<?xml version=\"1.0\"?><ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
        "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Sec</text></navLabel>"
        "<content src=\"ch1.xhtml#sec1\"/></navPoint></navMap></ncx>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml",
        "<html><body><h1 id=\"sec1\">Ch\xC6\xB0\xC6\xA1ng 1</h1>"
        "<p>Xin ch\xC3\xA0o Vi\xE1\xBB\x87t Nam.</p>"
        "<table><tr><td>ColA</td><td>ColB</td></tr></table>"
        "</body></html>"));
    return buildZipFixture(files);
}

QString checkV1ToV2Upgrade(const StoragePaths &paths)
{
    // The scratch root was just removed; SQLite does not create the folder of its file.
    if (!QDir().mkpath(paths.root())) {
        return "cannot create the scratch folder";
    }
    const QString dbFile = paths.root() + "/legacy-v1.sqlite";
    QFile::remove(dbFile);
    QFile::remove(dbFile + "-wal");
    QFile::remove(dbFile + "-shm");
    const QString conn = "selftest-bbif-v1";
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(dbFile);
        if (!db.open()) {
            return "cannot create scratch v1 db";
        }
        QSqlQuery q(db);
        const QStringList v1 = schemaStepStatements(1);
        for (int i = 0; i < v1.size(); ++i) {
            if (!q.exec(v1.at(i))) {
                return "v1 ddl failed: " + q.lastError().text();
            }
        }
        if (!q.exec("PRAGMA user_version = 1") ||
            !q.exec("INSERT INTO books (id, format, title, sha256, state, content_format_version, added_at)"
                    " VALUES ('00000000-0000-4000-8000-000000000077', 'epub', 'Legacy', 'abc', 'READY', 2, 100)") ||
            !q.exec("INSERT INTO reading_state (book_id, chapter_href, spine_index, char_offset, snippet, content_version, font_config_key, updated_at)"
                    " VALUES ('00000000-0000-4000-8000-000000000077', 'ch1.xhtml', 0, 12, 'Xin chao', 'v1', 'fk1', 100)") ||
            !q.exec("INSERT INTO bookmarks (book_id, chapter_href, spine_index, char_offset, snippet, content_version, font_config_key, label, created_at)"
                    " VALUES ('00000000-0000-4000-8000-000000000077', 'ch1.xhtml', 0, 5, 'Chap', 'v1', 'fk1', '', 100)")) {
            return "v1 seed failed: " + q.lastError().text();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(conn);

    {
        Database db(conn);
        QString error;
        if (!db.open(dbFile, &error)) {
            return "v1->v2 upgrade open failed: " + error;
        }
        if (db.schemaVersion() != latestSchemaVersion()) {
            return QString("expected the latest schema, got v%1").arg(db.schemaVersion());
        }
        {
            QSqlQuery q(QSqlDatabase::database(conn, false));
            if (!q.exec("PRAGMA busy_timeout") || !q.next() || q.value(0).toInt() != 5000) {
                return "busy_timeout is not 5000";
            }
            if (!q.exec("SELECT native_format_version, active_generation FROM books WHERE id = '00000000-0000-4000-8000-000000000077'") ||
                !q.next() || q.value(0).toInt() != 0 || !q.value(1).toString().isEmpty()) {
                return "v2 books columns missing or wrong default";
            }
            if (!q.exec("SELECT char_offset, offset_unit FROM reading_state WHERE book_id = '00000000-0000-4000-8000-000000000077'") ||
                !q.next() || q.value(0).toInt() != 12 || q.value(1).toString() != "codepoint") {
                return "v2 reading_state legacy or new column mismatch";
            }
            if (!q.exec("SELECT char_offset, offset_unit FROM bookmarks WHERE book_id = '00000000-0000-4000-8000-000000000077'") ||
                !q.next() || q.value(0).toInt() != 5 || q.value(1).toString() != "codepoint") {
                return "v2 bookmarks legacy or new column mismatch";
            }
        }
        db.close();
    }
    QFile::remove(dbFile);
    QFile::remove(dbFile + "-wal");
    QFile::remove(dbFile + "-shm");
    return QString();
}

class BbifCase : public SelfTestCase
{
public:
    QString id() const { return "bbif"; }
    QString englishName() const { return "BBIF store, Schema v2 & integrity"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "BBIF content store"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks SQLite v1->v2 upgrade, EPUB/MOBI6/TXT to BBIF conversion, CRC recovery, cancel cleanup, and original preservation in a scratch folder.");
    }
    int timeoutMs() const { return 120000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-bbif";
        ImportJob::removeTree(root);
        QString details;
        QString error;
        {
            const StoragePaths paths(root);
            error = checkV1ToV2Upgrade(paths);
            if (error.isEmpty()) {
                Database db(kConnection);
                if (!db.open(paths.databaseFile(), &error)) {
                    error = "scratch database: " + error;
                } else {
                    error = runAll(paths, &details);
                }
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, details);
    }

private:
    static QString runAll(const StoragePaths &paths, QString *details)
    {
        QString err;
        FixtureImporter job(paths, kConnection);

        // 1. EPUB import -> on-demand BBIF prep -> TOC fragment + CRC recovery + original invariance.
        const QString epubSrc = paths.root() + "/source/bbif.epub";
        if (!writeFile(epubSrc, sampleBbifEpub())) {
            return "cannot write sample EPUB";
        }
        const ImportOutcome epubImp = job.run(epubSrc);
        if (epubImp.status != kImportDone || epubImp.bookId.isEmpty()) {
            return "EPUB import failed: " + epubImp.detail;
        }
        const QString epubOrig = epubSrc;  // registered in place: the source file is the original
        const QByteArray origBefore = fileBytes(epubOrig);
        BbifPreparationService prep(paths, kConnection);
        const BbifPrepOutcome p1 = prep.ensurePrepared(epubImp.bookId, 0, 0, true);
        if (!p1.ready || p1.generation.isEmpty()) {
            return "EPUB BBIF prep failed: " + p1.detail;
        }
        BbifStore store(paths);
        if (!store.open(epubImp.bookId, p1.generation, &err) || !store.verifyIntegrity(&err)) {
            return "EPUB BbifStore verify failed: " + err;
        }
        unsigned long tocBlk = 0;
        unsigned long tocCp = 0;
        if (!resolveTocFragment(store.toc(), "OEBPS/ch1.xhtml", "sec1", &tocBlk, &tocCp)) {
            return "EPUB TOC #sec1 fragment did not resolve";
        }
        // Corrupt content.bin and confirm verifyFull triggers automatic rebuild.
        const QString contentBin = store.generationDir() + "/content.bin";
        store.close();
        QByteArray corrupted = fileBytes(contentBin);
        if (corrupted.isEmpty()) {
            return "content.bin empty";
        }
        corrupted[corrupted.size() - 1] = static_cast<char>(corrupted.at(corrupted.size() - 1) ^ 0xFF);
        if (!writeFile(contentBin, std::string(corrupted.constData(), static_cast<std::size_t>(corrupted.size())))) {
            return "cannot write corrupted content.bin";
        }
        if (store.open(epubImp.bookId, p1.generation, &err) && store.verifyIntegrity(&err)) {
            return "corrupted content.bin passed verifyIntegrity";
        }
        store.close();
        const BbifPrepOutcome pRepaired = prep.ensurePrepared(epubImp.bookId, 0, 0, true);
        if (!pRepaired.ready || !pRepaired.rebuilt || pRepaired.generation == p1.generation) {
            return "BBIF corruption recovery failed: " + pRepaired.detail;
        }
        if (fileBytes(epubOrig) != origBefore) {
            return "original EPUB was modified";
        }

        // 2. MOBI 6 -> BBIF.
        const QString mobiSrc = paths.root() + "/source/bbif.mobi";
        // A valid JPEG image record: an empty one is corrupt MOBI data (libmobi error 3).
        const std::string jpeg = drawnImage("JPEG", 100, 150);
        if (jpeg.empty()) {
            return "the JPEG encoder is missing (cannot draw the MOBI image)";
        }
        if (!writeFile(mobiSrc, mobi6Fixture(jpeg))) {
            return "cannot write sample MOBI 6";
        }
        const ImportOutcome mobiImp = job.run(mobiSrc);
        if (mobiImp.status != kImportDone || mobiImp.bookId.isEmpty()) {
            return "MOBI import failed: " + mobiImp.detail;
        }
        const BbifPrepOutcome pm = prep.ensurePrepared(mobiImp.bookId, 0, 0, true);
        if (!pm.ready || !store.open(mobiImp.bookId, pm.generation, &err) ||
            !store.verifyIntegrity(&err)) {
            return "MOBI BBIF failed: " + pm.detail + " " + err;
        }
        store.close();

        // 3. TXT -> BBIF (part-0001) + remapLegacyAnchor + cancel + cleanCaches.
        const QString txtSrc = paths.root() + "/source/bbif.txt";
        if (!writeFile(txtSrc, "First line here\n\nSecond paragraph with Vietnamese: Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t.\n")) {
            return "cannot write sample TXT";
        }
        const ImportOutcome txtImp = job.run(txtSrc);
        if (txtImp.status != kImportDone || txtImp.bookId.isEmpty()) {
            return "TXT import failed: " + txtImp.detail;
        }
        const BbifPrepOutcome pt = prep.ensurePrepared(txtImp.bookId, 0, 0, true);
        if (!pt.ready || !store.open(txtImp.bookId, pt.generation, &err) ||
            store.manifest().chapters.empty() ||
            store.manifest().chapters[0].href != "part-0001") {
            return "TXT BBIF missing part-0001";
        }
        const Anchor leg = makeAnchor("part-0001", 0, 10, "Second paragraph", "v1");
        const BbifRemapResult remapped = remapLegacyAnchor(leg, toStd(pt.generation), store);
        if (!remapped.ok || !remapped.matchedBySnippet || remapped.anchor.chapterHref != "part-0001") {
            return "TXT legacy anchor remap failed";
        }
        store.close();

        // Cancel test leaves no staging dir.
        QAtomicInt cancel(1);
        const BbifBuildOutcome cancelled =
            BbifBuilder(paths).build(txtImp.bookId, "txt", txtSrc, "sha", &cancel, 0);
        const QString stagingPath = paths.bbifStagingDirectory(txtImp.bookId);
        const bool wrongError = cancelled.error != kParseErrorCancelled;
        const bool stagingLeft = QFileInfo(stagingPath).exists();
        if (wrongError || stagingLeft) {
            // Debug-only diagnosis: say which condition failed and whether a stuck
            // FaultInjector "crashed" flag (it turns removeTree into a no-op) explains the leftover.
            QString msg;
            if (wrongError) {
                msg = QString("cancelled BBIF build: error was %1: %2")
                          .arg(static_cast<int>(cancelled.error))
                          .arg(cancelled.detail);
            }
            if (stagingLeft) {
                if (!msg.isEmpty()) {
                    msg += "; ";
                }
                msg += "cancelled BBIF build: staging left at " + stagingPath;
            }
            const bool crashed = BR_FAULT_CRASHED();
            const bool removed = stagingLeft ? ImportJob::removeTree(stagingPath) : true;
            return msg + QString(" (BR_FAULT_CRASHED=%1, final removeTree=%2)")
                             .arg(crashed ? "true" : "false")
                             .arg(removed ? "true" : "false");
        }
        if (!paths.cleanCaches(false) || !QFileInfo(epubOrig).isFile() ||
            !QFileInfo(paths.databaseFile()).isFile()) {
            return "cleanCaches removed protected original or db";
        }
        // 4. EPUB links with fragments.
        const QString linkError = checkBbifLinks(paths, job, prep);
        if (!linkError.isEmpty()) {
            return linkError;
        }
        // 4b. A bold first paragraph must not make plain paragraphs bold (style 0 is plain, BBIF v2).
        const QString styleError = checkBbifPlainStyle(paths, job, prep);
        if (!styleError.isEmpty()) {
            return styleError;
        }
        // 5. Search in book: matching rules, the 100-result cap, cancel.
        const QString searchError = checkBookSearch(paths, job, prep);
        if (!searchError.isEmpty()) {
            return searchError;
        }
        *details = QString("schema v2 + WAL/busy_timeout, EPUB (%1), MOBI6 (%2), TXT (%3), CRC recovery, cancel, links, plain style 0 & book search OK")
                       .arg(pRepaired.generation, pm.generation, pt.generation);
        return QString();
    }
};

} // namespace

SelfTestCase *createBbifSelfTest()
{
    return new BbifCase();
}

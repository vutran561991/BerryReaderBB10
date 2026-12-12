#include "selftestnativereader.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QStringList>
#include <QtSql/QSqlDatabase>

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/bookmarks.h"
#include "core/paginator.h"
#include "core/textlayout.h"
#include "core/zipfixture.h"
#include "platform/bbifprep.h"
#include "platform/bbifstore.h"
#include "platform/bookmarkrepository.h"
#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/harfbuzzshaper.h"
#include "platform/icutextanalyzer.h"
#include "platform/importjob.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfixture.h"
#include "selftestnativereaderopen.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-native-reader";

std::string toStd(const QString &s)
{
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

QByteArray readAllBytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

std::string makeParityEpub()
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
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Parity Book</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>vi</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000099</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/></manifest>"
        "<spine toc=\"ncx\"><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine></package>"));
    files.push_back(ZipFixtureEntry("OEBPS/toc.ncx",
        "<?xml version=\"1.0\"?><ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
        "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Ch1</text></navLabel>"
        "<content src=\"ch1.xhtml\"/></navPoint>"
        "<navPoint id=\"n2\" playOrder=\"2\"><navLabel><text>Sec2</text></navLabel>"
        "<content src=\"ch2.xhtml#sec2\"/></navPoint></navMap></ncx>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml",
        "<html><body><p>Ch\xC6\xB0\xC6\xA1ng m\xE1\xBB\x99t.</p></body></html>"));
    files.push_back(ZipFixtureEntry("OEBPS/ch2.xhtml",
        "<html><body><p>First paragraph.</p><h2 id=\"sec2\">Second section Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t.</h2></body></html>"));
    return buildZipFixture(files);
}

class NativeReaderCase : public SelfTestCase
{
public:
    QString id() const { return "native-reader"; }
    QString englishName() const { return "Native reader parity and dual anchors"; }
    QString title() const
    {
        return QCoreApplication::translate("SelfTest", "Native reader parity");
    }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Imports a scratch EPUB with legacy anchor and bookmark, runs on-demand BBIF preparation, verifies TOC/bookmark/rotation/theme anchor invariance.");
    }

    SelfTestOutcome execute()
    {
        const QString root = QDir::currentPath() + "/data/selftest-nativereader";
        ImportJob::removeTree(root);
        const StoragePaths paths(root);
        QStringList notes;
        QString err;

        {
            Database db(kConnection);
            if (!db.open(paths.databaseFile(), &err)) {
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "db open: " + err);
            }
            const QString epubPath = root + "/sample.epub";
            QDir().mkpath(root);
            const std::string zip = makeParityEpub();
            QFile out(epubPath);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
                out.write(zip.data(), static_cast<qint64>(zip.size())) != static_cast<qint64>(zip.size())) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "write scratch epub failed");
            }
            out.close();

            // The book is registered in place and the queue builds its first generation.
            // The reader never builds, so the loadBook below reads the queue-built book; the fixture
            // then drops the generation again to look like an older book.
            const QString origFile = epubPath;
            const QByteArray origBefore = readAllBytes(origFile);
            const ImportOutcome imported = FixtureImporter(paths, kConnection).run(epubPath);
            if (imported.status != kImportDone || imported.bookId.isEmpty()) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "fixture import failed: " + imported.detail);
            }
            const QString bookId = imported.bookId;
            BookRepository books(kConnection);
            QAtomicInt cancel(0);

            ReadingRepository readingRepo(kConnection);
            ReadingBook rb;
            if (readingRepo.loadBook(bookId, &rb, &err) != kReadingOk || rb.chapterHrefs.size() < 2) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "loadBook failed: " + err);
            }
            books.updateNativeGeneration(bookId, 0, QString(), &err);
            const Anchor legacyPos = makeAnchor(toStd(rb.chapterHrefs.at(1)), 1, 10,
                                                "Second", "v-legacy");
            if (!readingRepo.saveReadingState(bookId, legacyPos, "fk1-test", &err, 0)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "saveReadingState legacy failed: " + err);
            }
            BookmarkRepository bmRepo(kConnection);
            if (!bmRepo.insert(bookId, legacyPos, "fk1-test", 0, &err, 0)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "insert legacy bookmark failed: " + err);
            }

            // Trigger on-demand BBIF preparation and remap legacy anchor.
            const BbifPrepOutcome prep = BbifPreparationService(paths, kConnection)
                .ensurePrepared(bookId, &cancel, 0, true);
            if (!prep.ready || prep.generation.isEmpty()) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "on-demand BBIF prep failed: " + prep.detail);
            }
            BbifStore store(paths);
            if (!store.open(bookId, prep.generation, &err)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "BbifStore open failed: " + err);
            }
            const BbifRemapResult remap = remapLegacyAnchor(legacyPos, toStd(prep.generation), store);
            if (!remap.ok || remap.anchor.spineIndex != 1) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "remapLegacyAnchor failed");
            }
            unsigned long fragBlk = 0;
            unsigned long fragCp = 0;
            if (!resolveTocFragment(store.toc(), toStd(rb.chapterHrefs.at(1)), "sec2",
                                    &fragBlk, &fragCp)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "resolveTocFragment #sec2 failed");
            }

            // Dual-store BBIF anchor alongside the legacy anchor and read both back.
            if (!readingRepo.saveReadingState(bookId, legacyPos, "fk1-test", &err, &remap.anchor) ||
                !bmRepo.insert(bookId, legacyPos, "fk1-test", 0, &err, &remap.anchor)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "dual save failed: " + err);
            }
            ReadingBook after;
            QList<StoredBookmark> bms;
            if (readingRepo.loadBook(bookId, &after, &err) != kReadingOk || !after.hasBbifPosition ||
                after.bbifPosition.generation != toStd(prep.generation) ||
                !bmRepo.list(bookId, &bms, &err) || bms.size() != 2 || !bms.at(1).hasBbifAnchor) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "dual read-back mismatch");
            }

            // Native layout, theme key invariance, and rotation anchor invariance.
            HarfBuzzShaper shaper((QCoreApplication::applicationDirPath() + "/assets/fonts").toUtf8().constData());
            IcuBidiAnalyzer bidi;
            IcuLineBreakAnalyzer breaker;
            TextLayout layout(&bidi, &breaker, &shaper);
            std::vector<BbifBlockData> chBlocks;
            unsigned long firstBlk = 0;
            unsigned long blkCount = 0;
            if (!store.reader().findChapterRange(1, &firstBlk, &blkCount) || blkCount == 0) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "chapter 1 blocks missing");
            }
            std::vector<unsigned long> chunkIds;
            std::vector<unsigned long> cumCps;
            for (unsigned long b = 0; b < blkCount; ++b) {
                BbifBlockData bd;
                BbifIndexRecord ir;
                if (!store.readBlock(firstBlk + b, &bd) ||
                    !store.reader().readIndexRecord(firstBlk + b, &ir)) {
                    db.close();
                    ImportJob::removeTree(root);
                    return SelfTestOutcome(kStatusFail, "readBlock failed");
                }
                chBlocks.push_back(bd);
                chunkIds.push_back(ir.chunkId);
                cumCps.push_back(ir.cumCodepoints);
            }
            ReaderStyle rs;
            rs.paged = true;
            rs.paper = "warm";
            const std::string lkSepia = layoutConfigKey("literata", rs, 1440, 1440);
            rs.paper = "night";
            if (layoutConfigKey("literata", rs, 1440, 1440) != lkSepia) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "paper changed layoutConfigKey");
            }
            std::vector<LayoutBlock> laid1, laid2;
            const LayoutConfig cfgPortrait = makeLayoutConfig("literata", rs, 720, 1280);
            const LayoutConfig cfgLandscape = makeLayoutConfig("literata", rs, 1280, 720);
            if (!layout.layoutChunkWindow(chBlocks, chunkIds, cumCps, store.styles(), cfgPortrait, &laid1) ||
                !layout.layoutChunkWindow(chBlocks, chunkIds, cumCps, store.styles(), cfgLandscape, &laid2)) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "layoutChunkWindow failed");
            }
            Paginator paginator;
            std::vector<PageSlice> p1, p2;
            paginator.buildPages(laid1, cfgPortrait, &p1);
            paginator.buildPages(laid2, cfgLandscape, &p2);
            const int idx2 = paginator.findPageForLocation(p2, laid2, remap.anchor.blockId,
                                                           remap.anchor.codepointOffset);
            if (p1.empty() || p2.empty() || idx2 < 0 || idx2 >= static_cast<int>(p2.size())) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "rotation relayout locate failed");
            }
            if (readAllBytes(origFile) != origBefore) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, "original file mutated");
            }
            notes << QString("on-demand BBIF gen=%1, remap chapter=%2 (snippet=%3), dual bookmarks=%4, rotation pages=%5->%6")
                         .arg(prep.generation)
                         .arg(remap.anchor.spineIndex)
                         .arg(remap.matchedBySnippet ? "yes" : "prop")
                         .arg(bms.size())
                         .arg(p1.size())
                         .arg(p2.size());

            // Last, so the checks above always run: an SVG-cover or empty first chapter is skipped
            // and a book with no readable chapter fails cleanly.
            const QString coverFail = checkEmptyChapterOpens(paths, kConnection, &notes);
            if (!coverFail.isEmpty()) {
                db.close();
                ImportJob::removeTree(root);
                return SelfTestOutcome(kStatusFail, coverFail + " [other checks passed: " +
                                                        notes.join("; ") + "]");
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(kConnection);
        ImportJob::removeTree(root);
        return SelfTestOutcome(kStatusPass, notes.join("; "));
    }
};

} // namespace

SelfTestCase *createNativeReaderSelfTest()
{
    return new NativeReaderCase();
}

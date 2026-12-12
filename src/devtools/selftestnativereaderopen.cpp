#include "selftestnativereaderopen.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QDir>
#include <QtCore/QFile>

#include <string>
#include <vector>

#include "core/chapterskip.h"
#include "core/readingplan.h"
#include "core/zipfixture.h"
#include "epubsamples.h"
#include "platform/bbifprep.h"
#include "platform/bookrepository.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestfixture.h"
#include "selfteststressparts.h"

using namespace berryreader::core;

namespace {

const int kOpenTimeoutMs = 30000;

/** What a spine item of a fixture book holds. */
enum PageKind { kPageSvgCover, kPageEmpty, kPageText };

/** One fixture: its spine, the chapter the open must land on (-1: the open must fail) and an id. */
struct OpenCase {
    const char *name;
    char shaTail;                 ///< Last hex digit of the fake file hash (unique per fixture).
    std::vector<PageKind> spine;
    int expectChapter;
};

std::string page(const std::string &title, const std::string &body)
{
    return "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>" +
           title + "</title></head><body>" + body + "</body></html>";
}

std::string pageBody(PageKind kind)
{
    switch (kind) {
    case kPageSvgCover:
        return page("Cover",
            "<div><svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
            "version=\"1.1\" width=\"100%\" height=\"100%\" viewBox=\"0 0 60 80\" preserveAspectRatio=\"xMidYMid meet\">"
            "<image width=\"60\" height=\"80\" xlink:href=\"cover.jpg\"/></svg></div>");
    case kPageEmpty:
        return page("Blank", "<div></div>");
    case kPageText:
        break;
    }
    return page("Text", "<h1>One</h1><p>The first readable paragraph of the first text chapter.</p>"
                        "<p>A second paragraph so that the chapter has more than one block.</p>");
}

/** An EPUB 2 whose spine items are the given pages; the table of contents points at the last one. */
std::string makeEpub(const OpenCase &c)
{
    std::vector<ZipFixtureEntry> files;
    ZipFixtureEntry mime("mimetype", "application/epub+zip");
    mime.deflate = false;
    files.push_back(mime);
    files.push_back(ZipFixtureEntry("META-INF/container.xml",
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>"));
    std::string manifest;
    std::string spine;
    for (std::size_t i = 0; i < c.spine.size(); ++i) {
        const char digit = static_cast<char>('0' + i);
        const std::string name = std::string("ch") + digit + ".xhtml";
        manifest += "<item id=\"c" + std::string(1, digit) + "\" href=\"" + name +
                    "\" media-type=\"application/xhtml+xml\"/>";
        spine += "<itemref idref=\"c" + std::string(1, digit) + "\"/>";
        files.push_back(ZipFixtureEntry("OEBPS/" + name, pageBody(c.spine[i])));
    }
    const std::string last = std::string("ch") + static_cast<char>('0' + c.spine.size() - 1) + ".xhtml";
    files.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Open Case</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>en</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-0000000000a" +
        std::string(1, c.shaTail) + "</dc:identifier></metadata><manifest>" + manifest +
        "<item id=\"img\" href=\"cover.jpg\" media-type=\"image/jpeg\"/>"
        "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/></manifest>"
        "<spine toc=\"ncx\">" + spine + "</spine></package>"));
    files.push_back(ZipFixtureEntry("OEBPS/toc.ncx",
        "<?xml version=\"1.0\"?><ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
        "<navMap><navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>Start</text></navLabel>"
        "<content src=\"" + last + "\"/></navPoint></navMap></ncx>"));
    files.push_back(ZipFixtureEntry("OEBPS/cover.jpg", drawnImage("JPEG", 60, 80)));
    return buildZipFixture(files);
}

/** Imports and prepares one fixture book, opens chapter 0 through the engine and checks the result. */
QString runCase(const StoragePaths &paths, const QString &connection, const OpenCase &c,
                QStringList *notes)
{
    const QString label = QString("open case \"%1\"").arg(QString::fromLatin1(c.name));
    QString err;
    const std::string zip = makeEpub(c);
    const QString origFile = paths.root() + "/source/" + QString::fromLatin1(c.name) + ".epub";
    QDir().mkpath(paths.root() + "/source");
    QFile out(origFile);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        out.write(zip.data(), static_cast<qint64>(zip.size())) != static_cast<qint64>(zip.size())) {
        return label + ": write scratch epub failed";
    }
    out.close();

    // Registered in place; the queue builds it. A book without text is registered but its
    // build fails, so only the book id counts here: the preparation below reports the outcome.
    const ImportOutcome imported = FixtureImporter(paths, connection).run(origFile);
    if (imported.bookId.isEmpty()) {
        return label + ": import failed: " + imported.detail;
    }
    const QString bookId = imported.bookId;
    QAtomicInt cancel(0);
    const BbifPrepOutcome prep = BbifPreparationService(paths, connection)
        .ensurePrepared(bookId, &cancel, 0, true);
    if (c.expectChapter < 0 && !prep.ready) {
        // The builder refuses a book without text before the engine sees it; the reader must
        // then say "no readable text" and offer no rebuild (same mapping as ReadingWorker).
        const ReadingError shown = readingErrorForPrepFail(prep.error, prep.parseError);
        if (prep.parseError != kParseErrorNoContent || shown != kReadingNoReadableText ||
            readingErrorOffersRebuild(shown)) {
            return label + QString(": preparation failed with parse error %1, reading error %2: ")
                               .arg(int(prep.parseError)).arg(int(shown)) + prep.detail;
        }
        *notes << QString("%1: no readable chapter reported at preparation, no page").arg(label);
        return QString();
    }
    if (!prep.ready || prep.generation.isEmpty()) {
        return label + ": BBIF prep failed: " + prep.detail;
    }
    ReadingRepository readingRepo(connection);
    ReadingBook rb;
    if (readingRepo.loadBook(bookId, &rb, &err) != kReadingOk ||
        rb.chapterHrefs.size() != static_cast<int>(c.spine.size())) {
        return label + ": loadBook failed: " + err;
    }

    // The path of a real open: engine on its worker thread, chapter 0 at the chapter start.
    StressBook book;
    book.bookId = bookId;
    book.generation = prep.generation;
    book.chapterHrefs = rb.chapterHrefs;
    StressRig rig(paths.root(), 400, 300);
    rig.queueOpen(book);
    // The open is a barrier job: once the worker is idle, it has either drawn a page or failed.
    rig.idle(kOpenTimeoutMs);
    const int frames = rig.sink.count();
    const int failures = rig.sink.failCount();

    if (c.expectChapter < 0) {
        const QString want = QString::fromLatin1(openFailReason(kOpenFailNoReadableChapter));
        if (frames > 0) {
            return label + ": a book with no readable chapter drew a page";
        }
        if (failures == 0) {
            return label + ": open produced neither a page nor an error in 30 s";
        }
        if (rig.sink.lastFailure() != want) {
            return label + ": failed with \"" + rig.sink.lastFailure() + "\", expected \"" + want + "\"";
        }
        *notes << QString("%1: no readable chapter reported, no page").arg(label);
        return QString();
    }
    if (failures > 0) {
        return label + ": open failed with \"" + rig.sink.lastFailure() +
               "\" (see the [native] open fail log line for the branch code)";
    }
    if (frames == 0) {
        return label + ": open produced neither a page nor an error in 30 s";
    }
    const StressFrameSink::Frame first = rig.sink.last();
    if (first.spine != c.expectChapter || first.pages <= 0) {
        return label + QString(": first page is chapter %1 with %2 page(s), expected chapter %3")
                           .arg(first.spine).arg(first.pages).arg(c.expectChapter);
    }
    *notes << QString("%1: opened chapter %2 of %3, first page drawn (%4 pages)")
                  .arg(label).arg(first.spine).arg(rb.chapterHrefs.size()).arg(first.pages);
    return QString();
}

} // namespace

QString checkEmptyChapterOpens(const StoragePaths &paths, const QString &connection,
                               QStringList *notes)
{
    OpenCase svg;
    svg.name = "svg cover first";
    svg.shaTail = 'e';
    svg.spine.push_back(kPageSvgCover);
    svg.spine.push_back(kPageText);
    svg.expectChapter = 1;

    OpenCase blank;
    blank.name = "empty first chapter";
    blank.shaTail = 'f';
    blank.spine.push_back(kPageEmpty);
    blank.spine.push_back(kPageText);
    blank.expectChapter = 1;

    OpenCase none;
    none.name = "all chapters empty";
    none.shaTail = 'd';
    none.spine.push_back(kPageSvgCover);
    none.spine.push_back(kPageEmpty);
    none.expectChapter = -1;

    const OpenCase *cases[3] = { &svg, &blank, &none };
    for (int i = 0; i < 3; ++i) {
        const QString fail = runCase(paths, connection, *cases[i], notes);
        if (!fail.isEmpty()) {
            return fail;
        }
    }
    return QString();
}

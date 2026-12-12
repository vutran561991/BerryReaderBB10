#include "selftestbbiflinks.h"
#include "selftestfixture.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/zipfixture.h"
#include "platform/bbifprep.h"
#include "platform/bbifstore.h"
#include "platform/importjob.h"

using namespace berryreader::core;

namespace {

std::string linkEpub()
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
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>BBIF links</dc:title>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000089</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine></package>"));
    // Blocks 0 and 1.
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml",
        "<html><body><p><a href=\"ch2.xhtml#n1\">one</a> <a href=\"ch2.xhtml#n2\">two</a> "
        "<a href=\"#end\">end</a> <a href=\"http://example.com/x\">out</a> "
        "<a href=\"../../x.xhtml\">climb</a> <a href=\"ch2.xhtml#none\">gone</a></p>"
        "<p id=\"end\">The end.</p></body></html>"));
    // Blocks 2 to 5.
    files.push_back(ZipFixtureEntry("OEBPS/ch2.xhtml",
        "<html><body><h1>Notes</h1><p id=\"n1\">First note.</p><p id=\"n2\">Second note.</p>"
        "<p><a href=\"ch1.xhtml#end\">back</a></p></body></html>"));
    return buildZipFixture(files);
}

/** "chapter:block" of every link run of one prepared block, space separated. */
QString linksOf(const BbifStore &store, unsigned long blockId)
{
    BbifBlockData block;
    QString error;
    if (!store.readBlock(blockId, &block, &error)) {
        return "unreadable: " + error;
    }
    QStringList out;
    for (std::size_t i = 0; i < block.inlineRuns.size(); ++i) {
        const BbifInlineRun &r = block.inlineRuns[i];
        if ((r.flags & kInlineLink) == 0) {
            continue;
        }
        out << QString("%1:%2").arg(r.targetChapterIndex).arg(
            r.targetBlockId == kBbifNoBlock ? QString("top") : QString::number(r.targetBlockId));
    }
    return out.join(" ");
}

} // namespace

QString checkBbifLinks(const StoragePaths &paths, FixtureImporter &job, BbifPreparationService &prep)
{
    const QString source = paths.root() + "/source/links.epub";
    const std::string bytes = linkEpub();
    QFile out(source);
    if (!QDir().mkpath(QFileInfo(source).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        out.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size())) {
        return "cannot write the link EPUB";
    }
    out.close();
    const ImportOutcome imported = job.run(source);
    if (imported.status != kImportDone || imported.bookId.isEmpty()) {
        return "link EPUB import failed: " + imported.detail;
    }
    const BbifPrepOutcome prepared = prep.ensurePrepared(imported.bookId, 0, 0, true);
    BbifStore store(paths);
    QString error;
    if (!prepared.ready || !store.open(imported.bookId, prepared.generation, &error)) {
        return "link EPUB preparation failed: " + prepared.detail + " " + error;
    }
    const QString first = linksOf(store, 0);
    if (first != "1:3 1:4 0:1 1:top") {
        return "link targets of chapter 1 are wrong: " + first;
    }
    const QString back = linksOf(store, 5);
    if (back != "0:1") {
        return "link back to chapter 1 is wrong: " + back;
    }
    return QString();
}

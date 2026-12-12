#include "selftestbbifstyle.h"
#include "selftestfixture.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/zipfixture.h"
#include "platform/bbifprep.h"
#include "platform/bbifstore.h"
#include "platform/importjob.h"

using namespace berryreader::core;

namespace {

std::string boldFirstEpub()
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
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>BBIF bold first</dc:title>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-00000000008a</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/></spine></package>"));
    // Block 0 has a bold run (the first inline style of the book), block 1 is plain.
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml",
        "<html><body><p><b>Bold start</b> of the first paragraph.</p>"
        "<p>Plain second paragraph.</p></body></html>"));
    return buildZipFixture(files);
}

} // namespace

QString checkBbifPlainStyle(const StoragePaths &paths, FixtureImporter &job,
                            BbifPreparationService &prep)
{
    const QString source = paths.root() + "/source/boldfirst.epub";
    const std::string bytes = boldFirstEpub();
    QFile out(source);
    if (!QDir().mkpath(QFileInfo(source).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        out.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size())) {
        return "cannot write the bold-first EPUB";
    }
    out.close();
    const ImportOutcome imported = job.run(source);
    if (imported.status != kImportDone || imported.bookId.isEmpty()) {
        return "bold-first EPUB import failed: " + imported.detail;
    }
    const BbifPrepOutcome prepared = prep.ensurePrepared(imported.bookId, 0, 0, true);
    BbifStore store(paths);
    QString error;
    if (!prepared.ready || !store.open(imported.bookId, prepared.generation, &error)) {
        return "bold-first EPUB preparation failed: " + prepared.detail + " " + error;
    }
    if (store.manifest().formatVersion != kBbifVersion) {
        return QString("manifest format version is %1, expected %2")
            .arg(store.manifest().formatVersion).arg(kBbifVersion);
    }
    const std::vector<BbifStyleEntry> &styles = store.styles();
    if (styles.size() < 2 || styles[0].styleId != 0 || styles[0].fontWeight != 0) {
        return "style 0 is not the plain style";
    }
    BbifBlockData bold;
    BbifBlockData plain;
    if (!store.readBlock(0, &bold, &error) || !store.readBlock(1, &plain, &error)) {
        return "cannot read the bold-first blocks: " + error;
    }
    if (plain.styleId >= styles.size() || styles[plain.styleId].fontWeight != 0) {
        return "the plain paragraph resolves to a bold style";
    }
    if (bold.inlineRuns.empty() || bold.inlineRuns[0].styleId >= styles.size() ||
        styles[bold.inlineRuns[0].styleId].fontWeight == 0) {
        return "the <b> run does not resolve to a bold style";
    }
    return QString();
}

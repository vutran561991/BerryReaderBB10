// Device self-test "pause-in-place". Debug builds only (BR_DEVTOOLS).
#include "selftestdurable.h"

#include <QtCore/QAtomicInt>
#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QThread>

#include <cstdio>
#include <string>
#include <vector>

#include "core/zipfixture.h"
#include "epubsamples.h"
#include "platform/bbifbuilder.h"
#include "platform/bbifdigest.h"
#include "platform/bbifyield.h"
#include "platform/bookrepository.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const int kChapters = 30;
const int kParagraphs = 60;

/** A generated EPUB with many chapters and three images, so the build has many yield points. */
std::string pauseEpub()
{
    std::vector<ZipFixtureEntry> files;
    ZipFixtureEntry mime("mimetype", "application/epub+zip");
    mime.deflate = false;
    files.push_back(mime);
    files.push_back(ZipFixtureEntry("META-INF/container.xml",
        "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>"
        "</rootfiles></container>"));
    std::string manifestItems;
    std::string spineItems;
    for (int c = 0; c < kChapters; ++c) {
        char id[32];
        std::sprintf(id, "c%d", c);
        manifestItems += std::string("<item id=\"") + id + "\" href=\"" + id +
                         ".xhtml\" media-type=\"application/xhtml+xml\"/>";
        spineItems += std::string("<itemref idref=\"") + id + "\"/>";
    }
    for (int i = 0; i < 3; ++i) {
        char item[96];
        std::sprintf(item, "<item id=\"img%d\" href=\"images/p%d.png\" media-type=\"image/png\"/>", i, i);
        manifestItems += item;
    }
    files.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Pause test</dc:title>"
        "<dc:creator>Tester</dc:creator><dc:language>en</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000099</dc:identifier></metadata>"
        "<manifest>" + manifestItems + "</manifest><spine>" + spineItems + "</spine></package>"));
    for (int i = 0; i < 3; ++i) {
        char name[48];
        std::sprintf(name, "OEBPS/images/p%d.png", i);
        files.push_back(ZipFixtureEntry(name, drawnImage("PNG", 120 + i * 40, 90 + i * 30)));
    }
    for (int c = 0; c < kChapters; ++c) {
        char name[48];
        std::sprintf(name, "OEBPS/c%d.xhtml", c);
        std::string body = "<html><body><h1>Chapter ";
        char num[16];
        std::sprintf(num, "%d", c);
        body += std::string(num) + "</h1>";
        for (int p = 0; p < kParagraphs; ++p) {
            char para[160];
            std::sprintf(para, "<p>Paragraph %d of chapter %d: the quick brown fox jumps over the lazy dog.</p>", p, c);
            body += para;
        }
        if (c % 10 == 5) {
            char img[64];
            std::sprintf(img, "<p><img src=\"images/p%d.png\" alt=\"x\"/></p>", c / 10);
            body += img;
        }
        body += "</body></html>";
        files.push_back(ZipFixtureEntry(name, body));
    }
    return buildZipFixture(files);
}

bool writeFile(const QString &path, const std::string &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const bool ok = out.write(data.data(), static_cast<qint64>(data.size())) ==
                    static_cast<qint64>(data.size());
    out.close();
    return ok;
}

QByteArray readAll(const QString &path)
{
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

/** QThread::msleep is protected in Qt 4.8: this exposes it. */
class Sleeper : public QThread
{
public:
    static void ms(unsigned long t) { QThread::msleep(t); }
};

/** Runs one build on its own thread (the self-test thread controls the sink). */
class BuildThread : public QThread
{
public:
    BuildThread(const StoragePaths &paths, const QString &bookId, const QString &file,
                const QString &sha, BbifPauseSink *sink)
        : m_paths(paths), m_bookId(bookId), m_file(file), m_sha(sha), m_sink(sink), m_cancel(0) {}

    BbifBuildOutcome outcome;

protected:
    void run() { outcome = BbifBuilder(m_paths).build(m_bookId, "epub", m_file, m_sha, &m_cancel, m_sink); }

private:
    StoragePaths m_paths;
    QString m_bookId;
    QString m_file;
    QString m_sha;
    BbifPauseSink *m_sink;
    QAtomicInt m_cancel;
};

/** Waits (polling every 20 ms, bounded) until the build reported a checkpoint. */
bool waitForProgress(BbifPauseSink *sink, BuildThread *thread, int timeoutMs)
{
    for (int waited = 0; waited < timeoutMs && thread->isRunning(); waited += 20) {
        if (sink->lastCheckpoint().percent > 0) {
            return true;
        }
        Sleeper::ms(20);
    }
    return false;
}

bool waitUntilWaiting(BbifPauseSink *sink, BuildThread *thread, int timeoutMs)
{
    for (int waited = 0; waited < timeoutMs && thread->isRunning(); waited += 20) {
        if (sink->isWaiting()) {
            return true;
        }
        Sleeper::ms(20);
    }
    return false;
}

QString generationFile(const StoragePaths &paths, const QString &bookId, const BbifBuildOutcome &o,
                       const char *name)
{
    return paths.optimizedGenerationDirectory(bookId, o.generation) + "/" + name;
}

/** The two generations hold the same bytes; the manifest differs only by its generation id. */
QString compareGenerations(const StoragePaths &paths, const QString &bookId,
                           const BbifBuildOutcome &a, const BbifBuildOutcome &b)
{
    const char *const same[4] = {"content.bin", "content.idx", "styles.bin", "toc.json"};
    for (int i = 0; i < 4; ++i) {
        const QByteArray x = readAll(generationFile(paths, bookId, a, same[i]));
        if (x.isEmpty() || x != readAll(generationFile(paths, bookId, b, same[i]))) {
            return QString("%1 differs between the uninterrupted and the paused build").arg(same[i]);
        }
    }
    QByteArray ma = readAll(generationFile(paths, bookId, a, "manifest.json"));
    QByteArray mb = readAll(generationFile(paths, bookId, b, "manifest.json"));
    ma.replace(a.generation.toUtf8(), "GEN");
    mb.replace(b.generation.toUtf8(), "GEN");
    if (ma.isEmpty() || ma != mb) {
        return "manifest.json differs beyond the generation id";
    }
    if (!digestsEqual(a.digests.index, b.digests.index) ||
        !digestsEqual(a.digests.styles, b.digests.styles) ||
        !digestsEqual(a.digests.toc, b.digests.toc)) {
        return "the digests differ between the two builds";
    }
    return QString();
}

QString runPauseTest(QStringList *lines)
{
    const QString root = StoragePaths::defaultRoot() + "/selftest-pause";
    ImportJob::removeTree(root);
    const StoragePaths paths(root);
    const QString bookId = BookRepository::newBookId();
    const QString file = root + "/source/pause.epub";
    const std::string epub = pauseEpub();
    if (!writeFile(file, epub) || !QDir().mkpath(paths.bookDirectory(bookId))) {
        return "cannot write the scratch book";
    }
    const QString sha = QString::fromStdString(bbifSha256OfBytes(epub.data(), epub.size()));
    const QString staging = paths.bbifStagingDirectory(bookId);

    // 1. Uninterrupted build: the reference.
    BbifPauseSink plainSink;
    BuildThread plain(paths, bookId, file, sha, &plainSink);
    plain.start();
    if (!plain.wait(120000) || plain.outcome.error != kParseOk) {
        return "the uninterrupted build failed: " + plain.outcome.detail;
    }
    lines->append(QString("uninterrupted: %1 ms, %2 yield points, longest gap %3 us, weaker durability %4")
                      .arg(plain.outcome.ms).arg(plainSink.yieldCount()).arg(plainSink.longestGapUs())
                      .arg(plain.outcome.weakerDurability ? "yes" : "no"));

    // 2. Paused at the first checkpoint, held for two seconds, then resumed.
    BbifPauseSink sink;
    BuildThread paused(paths, bookId, file, sha, &sink);
    paused.start();
    if (!waitForProgress(&sink, &paused, 60000)) {
        return "no checkpoint was reported before the build ended";
    }
    sink.pause();
    if (!waitUntilWaiting(&sink, &paused, 20000)) {
        return "the build did not stop at a yield point after the pause request";
    }
    const BbifCheckpoint held = sink.lastCheckpoint();
    Sleeper::ms(2000);
    if (!paused.isRunning() || !QFileInfo(staging).isDir()) {
        return "the paused build lost its thread or its staging folder";
    }
    const BbifCheckpoint later = sink.lastCheckpoint();
    if (later.chapterIndex != held.chapterIndex || later.bytesProcessed != held.bytesProcessed) {
        return "progress moved while the build was paused";
    }
    if (QDir(paths.optimizedDirectory(bookId)).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() != 1) {
        return "a generation appeared while the build was paused";   // only the reference exists
    }
    sink.resume();
    if (!paused.wait(120000) || paused.outcome.error != kParseOk) {
        return "the resumed build failed: " + paused.outcome.detail;
    }
    const QString same = compareGenerations(paths, bookId, plain.outcome, paused.outcome);
    if (!same.isEmpty()) {
        return same;
    }
    lines->append(QString("paused at chapter %1 of %2, held 2000 ms, resumed: identical output; "
                          "%3 yield points, longest gap %4 us, %5 pause(s)")
                      .arg(held.chapterIndex + 1).arg(held.totalChapters).arg(sink.yieldCount())
                      .arg(sink.longestGapUs()).arg(sink.pauseCount()));

    // 3. Paused, then cancelled: the staging and the generation must be gone.
    BbifPauseSink cancelSink;
    BuildThread cancelled(paths, bookId, file, sha, &cancelSink);
    cancelled.start();
    if (!waitForProgress(&cancelSink, &cancelled, 60000)) {
        return "cancel case: no checkpoint was reported";
    }
    cancelSink.pause();
    if (!waitUntilWaiting(&cancelSink, &cancelled, 20000)) {
        return "cancel case: the build did not stop at a yield point";
    }
    cancelSink.cancel();
    if (!cancelled.wait(60000) || cancelled.outcome.error != kParseErrorCancelled) {
        return "cancel case: the build did not end as cancelled";
    }
    if (QFileInfo(staging).exists()) {
        return "cancel case: the staging folder was not removed";
    }
    if (QDir(paths.optimizedDirectory(bookId)).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() != 2) {
        return "cancel case: an extra generation was left";
    }
    lines->append("cancel while paused: ended as cancelled, staging removed, no extra generation");
    ImportJob::removeTree(root);
    return QString();
}

class PauseInPlaceCase : public SelfTestCase
{
public:
    QString id() const { return "pause-in-place"; }
    QString englishName() const { return "Pause in place: staging kept, same output"; }
    QString title() const { return "Pause in place"; }
    QString hint() const
    {
        return "Builds a generated EPUB three times: uninterrupted, paused and resumed (must give "
               "identical output) and paused then cancelled (staging must be removed). Logs the "
               "longest gap between yield points.";
    }
    int timeoutMs() const { return 300000; }

    SelfTestOutcome execute()
    {
        QStringList lines;
        const QString error = runPauseTest(&lines);
        if (!error.isEmpty()) {
            ImportJob::removeTree(StoragePaths::defaultRoot() + "/selftest-pause");
            return SelfTestOutcome(berryreader::core::kStatusFail, error + "\n" + lines.join("\n"));
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, lines.join("\n"));
    }
};

} // namespace

SelfTestCase *createPauseInPlaceSelfTest()
{
    return new PauseInPlaceCase();
}

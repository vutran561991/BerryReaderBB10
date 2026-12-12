#include "selftestbooksearch.h"
#include "selftestfixture.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtCore/QVariantMap>

#include <string>
#include <vector>

#include "core/textsearch.h"
#include "core/textshaping.h"
#include "core/zipfixture.h"
#include "platform/bbifprep.h"
#include "platform/bbifstore.h"
#include "platform/booksearch.h"
#include "platform/booksearchjob.h"
#include "platform/importjob.h"

using namespace berryreader::core;

namespace {

const int kRepeatedParagraphs = 120;

std::string searchEpub()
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
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>BBIF search</dc:title>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000090</dc:identifier></metadata>"
        "<manifest><item id=\"c1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine></package>"));
    // Blocks 0..3: "cafe" three ways (plain, upper case with an accent, decomposed accent) and a
    // Vietnamese word with tone marks. UTF-8 bytes are written as separate literals so a hex
    // escape never swallows the letter after it.
    std::string ch1 = "<html><body>";
    ch1 += "<p>I like cafe.</p>";
    ch1 += "<p>Un CAF\xC3\x89 noir.</p>";
    ch1 += "<p>cafe\xCC\x81 decomposed.</p>";
    ch1 += "<p>Ti\xE1\xBA\xBF" "ng Vi\xE1\xBB\x87" "t.</p>";
    ch1 += "</body></html>";
    files.push_back(ZipFixtureEntry("OEBPS/ch1.xhtml", ch1));
    std::string ch2 = "<html><body>";
    for (int i = 0; i < kRepeatedParagraphs; ++i) {
        ch2 += "<p>cafe number " + std::string(1, static_cast<char>('a' + i % 26)) + ".</p>";
    }
    ch2 += "</body></html>";
    files.push_back(ZipFixtureEntry("OEBPS/ch2.xhtml", ch2));
    return buildZipFixture(files);
}

/** Collects batches; may ask the search to stop after the first one. */
class CollectingSink : public IBookSearchSink
{
public:
    explicit CollectingSink(bool stopAfterFirstBatch) : m_stopAfterFirst(stopAfterFirstBatch), m_stop(false) {}

    bool shouldStop() const { return m_stop; }
    void onResults(const QVariantList &batch)
    {
        for (int i = 0; i < batch.size(); ++i) {
            results.append(batch.at(i));
        }
        if (m_stopAfterFirst) {
            m_stop = true;
        }
    }

    QVariantList results;

private:
    bool m_stopAfterFirst;
    bool m_stop;
};

FoldedText folded(const char *text)
{
    FoldedText f;
    normaliseQuery(text, &f);
    return f;
}

/** Lets the queued worker events run until the search is idle again (at most 10 s). */
bool drain(const BookSearch &search)
{
    QElapsedTimer clock;
    clock.start();
    while ((search.workerBusy() || search.running()) && clock.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        QEventLoop pause;  // QThread::msleep is protected in Qt 4.8
        QTimer::singleShot(5, &pause, SLOT(quit()));
        pause.exec();
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return !search.workerBusy() && !search.running();
}

/**
 * Stress: many restarts and cancels on one BookSearch. The worker count must stay 1 and
 * no event of an older run may be accepted. Numbers only; never waits on the search in a call
 * that is under test (drain() only pumps events).
 */
QString stressRestarts(const StoragePaths &paths, const QString &book, const QString &gen)
{
    BookSearch search(0, paths.root());
    BookSearchRecorder rec;
    QObject::connect(&search, SIGNAL(resultsAdded(QVariantList)), &rec, SLOT(onResults(QVariantList)));
    QObject::connect(&search, SIGNAL(finished(int, bool, bool)), &rec, SLOT(onFinished(int, bool, bool)));
    QObject::connect(&search, SIGNAL(failed(QString)), &rec, SLOT(onFailed(QString)));
    QObject::connect(&search, SIGNAL(runningChanged()), &rec, SLOT(onRunning()));

    // A. 60 restarts with a cancel every third one and a few event pumps in between.
    for (int i = 0; i < 60; ++i) {
        search.startForTest(book, gen, folded("cafe"));
        if (i % 3 == 2) {
            search.cancel();
        }
        if (i % 7 == 0) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
    }
    if (!drain(search)) {
        return "stress: the search did not become idle";
    }
    if (search.workerCount() != 1) {
        return QString("stress: worker count %1, expected 1").arg(search.workerCount());
    }

    // B. Several "cafe" runs replaced by one "viet" run: only its single result and one finished.
    rec.reset();
    for (int i = 0; i < 5; ++i) {
        search.startForTest(book, gen, folded("cafe"));
    }
    search.startForTest(book, gen, folded("viet"));
    if (!drain(search)) {
        return "stress B: the search did not become idle";
    }
    if (rec.results != 1 || rec.finishedDone != 1 || rec.finishedCancelled != 0 || rec.failedCount != 0) {
        return QString("stress B: results=%1 done=%2 cancelled=%3 failed=%4 (expected 1/1/0/0)")
            .arg(rec.results).arg(rec.finishedDone).arg(rec.finishedCancelled).arg(rec.failedCount);
    }

    // C. A refused request (no book here: "noBook") invalidates a running search.
    rec.reset();
    search.startForTest(book, gen, folded("cafe"));
    search.start("cafe");
    if (search.running() || rec.failedCount != 1) {
        return "stress C: a refused start did not stop the running search at once";
    }
    if (!drain(search)) {
        return "stress C: the search did not become idle";
    }
    if (rec.results != 0 || rec.finishedDone != 0 || rec.failedCount != 1) {
        return QString("stress C: stale events accepted: results=%1 done=%2 failed=%3")
            .arg(rec.results).arg(rec.finishedDone).arg(rec.failedCount);
    }

    // D. A cancel reports once and nothing of the cancelled run follows.
    rec.reset();
    search.startForTest(book, gen, folded("cafe"));
    search.cancel();
    if (search.running() || rec.finishedCancelled != 1) {
        return "stress D: cancel did not report at once";
    }
    if (!drain(search)) {
        return "stress D: the search did not become idle";
    }
    if (rec.results != 0 || rec.finishedDone != 0 || rec.finishedCancelled != 1 ||
        search.workerCount() != 1) {
        return QString("stress D: results=%1 done=%2 cancelled=%3 workers=%4")
            .arg(rec.results).arg(rec.finishedDone).arg(rec.finishedCancelled).arg(search.workerCount());
    }
    return QString();
}

} // namespace

QString checkBookSearch(const StoragePaths &paths, FixtureImporter &job, BbifPreparationService &prep)
{
    const QString source = paths.root() + "/source/search.epub";
    const std::string bytes = searchEpub();
    QFile out(source);
    if (!QDir().mkpath(QFileInfo(source).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        out.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size())) {
        return "cannot write the search EPUB";
    }
    out.close();
    const ImportOutcome imported = job.run(source);
    if (imported.status != kImportDone || imported.bookId.isEmpty()) {
        return "search EPUB import failed: " + imported.detail;
    }
    const BbifPrepOutcome prepared = prep.ensurePrepared(imported.bookId, 0, 0, true);
    if (!prepared.ready) {
        return "search EPUB preparation failed: " + prepared.detail;
    }
    const QString book = imported.bookId;
    const QString gen = prepared.generation;

    // 1. "cafe": plain, upper-case accented and decomposed forms, then the 100-result cap.
    CollectingSink all(false);
    BookSearchSummary s = runBookSearch(paths, book, gen, folded("cafe"), &all);
    if (!s.ok || s.cancelled || !s.truncated || s.count != 100 || all.results.size() != 100) {
        return QString("cafe search: ok=%1 count=%2 results=%3 truncated=%4 cancelled=%5")
            .arg(s.ok).arg(s.count).arg(all.results.size()).arg(s.truncated).arg(s.cancelled);
    }
    const QVariantMap r0 = all.results.at(0).toMap();
    const QVariantMap r1 = all.results.at(1).toMap();
    const QVariantMap r2 = all.results.at(2).toMap();
    if (r0.value("blockId").toULongLong() != 0 || r0.value("codepointOffset").toULongLong() != 7 ||
        r1.value("blockId").toULongLong() != 1 || r1.value("codepointOffset").toULongLong() != 3 ||
        r2.value("blockId").toULongLong() != 2 || r2.value("codepointOffset").toULongLong() != 0) {
        return "cafe search: anchors of the first three results are wrong";
    }
    if (!r1.value("snippetHtml").toString().contains(QString::fromUtf8("<b>CAF\xC3\x89</b>"))) {
        return "cafe search: the match is not wrapped in <b>";
    }
    int last = -1;
    for (int i = 0; i < all.results.size(); ++i) {
        const int permille = all.results.at(i).toMap().value("bookPermille").toInt();
        if (permille < last || permille < 0 || permille > 1000) {
            return "cafe search: bookPermille is not growing inside 0..1000";
        }
        last = permille;
    }

    // 2. A Vietnamese word found with plain letters; the anchor opens the right place.
    CollectingSink viet(false);
    s = runBookSearch(paths, book, gen, folded("viet"), &viet);
    if (!s.ok || s.count != 1 || s.truncated || viet.results.size() != 1) {
        return QString("viet search: ok=%1 count=%2").arg(s.ok).arg(s.count);
    }
    const QVariantMap hit = viet.results.at(0).toMap();
    BbifStore store(paths);
    QString error;
    BbifBlockData block;
    if (!store.open(book, gen, &error) ||
        !store.readBlock(hit.value("blockId").toULongLong(), &block, &error)) {
        return "viet search: block unreadable " + error;
    }
    const std::size_t byteAt = byteOffsetForCodepoint(
        block.text, static_cast<std::size_t>(hit.value("codepointOffset").toULongLong()));
    if (block.text.compare(byteAt, 2, "Vi") != 0 || hit.value("spineIndex").toInt() != 0) {
        return "viet search: the anchor does not point at the match";
    }
    if (!hit.value("snippetHtml").toString().contains(QString::fromUtf8("<b>Vi\xE1\xBB\x87t</b>"))) {
        return "viet search: wrong snippet markup";
    }

    // 3. An absent word.
    CollectingSink none(false);
    s = runBookSearch(paths, book, gen, folded("zzzz"), &none);
    if (!s.ok || s.count != 0 || s.truncated || s.cancelled || !none.results.isEmpty()) {
        return "absent word: something was found or the search failed";
    }

    // 4. Cancel after the first batch returns quickly and reports cancelled.
    CollectingSink early(true);
    QElapsedTimer clock;
    clock.start();
    s = runBookSearch(paths, book, gen, folded("cafe"), &early);
    if (!s.ok || !s.cancelled || s.count >= 100 || early.results.isEmpty() || clock.elapsed() > 2000) {
        return QString("cancel: ok=%1 cancelled=%2 count=%3 ms=%4")
            .arg(s.ok).arg(s.cancelled).arg(s.count).arg(clock.elapsed());
    }

    // 5. A generation that does not exist fails cleanly.
    CollectingSink missing(false);
    s = runBookSearch(paths, book, "g-missing", folded("cafe"), &missing);
    if (s.ok || s.error.isEmpty() || !missing.results.isEmpty()) {
        return "missing generation did not fail cleanly";
    }

    // 6. Restarts and cancels on the real BookSearch (one worker, no stale event).
    return stressRestarts(paths, book, gen);
}

#include "selfteststress.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QStringList>

#include "core/renderdiag.h"
#include "core/syntheticbook.h"
#include "platform/bbifbuilder.h"
#include "platform/bbifstore.h"
#include "platform/bookrepository.h"
#include "platform/importjob.h"
#include "platform/perfprobe.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestsynth.h"
#include "selfteststressparts.h"

namespace core = berryreader::core;

namespace {

/** Writes a synthetic book as a generation of a fresh book id. */
QString makeBook(const StoragePaths &paths, const core::SyntheticBook &book, StressBook *out)
{
    out->bookId = BookRepository::newBookId();
    out->generation = BbifBuilder::newGenerationId();
    QString error;
    if (!writeSyntheticGeneration(paths, out->bookId, out->generation, book, &error)) {
        return error;
    }
    // The names writeSyntheticGeneration gave the chapters in manifest.json.
    out->chapterHrefs.clear();
    for (std::size_t c = 0; c < book.chapters.size(); ++c) {
        out->chapterHrefs << QString("synthetic-%1.xhtml").arg(c + 1);
    }
    return QString();
}

/** Builds and checks the 10,000-page book; fills `big` and the chapter hrefs. */
QString buildBigBook(const StoragePaths &paths, StressBook *big, PerfProbe *perf,
                     QStringList *notes)
{
    core::SyntheticBook book;
    if (!core::makePagesBook(10000, 100, 1, &book) || book.pageEquivalents() < 10000) {
        return "the 10,000-page fixture was not built";
    }
    const unsigned long expectedCodepoints = book.totalCodepoints;
    QElapsedTimer clock;
    clock.start();
    QString error = makeBook(paths, book, big);
    if (!error.isEmpty()) {
        return error;
    }
    const long long writeMs = clock.elapsed();
    book = core::SyntheticBook();  // release the text before the store reads it back

    BbifStore store(paths);
    clock.start();
    if (!store.open(big->bookId, big->generation, &error) || !store.verifyIntegrity(&error)) {
        return "the 10,000-page book does not verify: " + error;
    }
    const long long verifyMs = clock.elapsed();
    unsigned long codepoints = 0;
    for (std::size_t i = 0; i < store.manifest().chapters.size(); ++i) {
        codepoints += store.manifest().chapters[i].codepoints;
    }
    if (store.manifest().chapterCount != 100 || codepoints != expectedCodepoints) {
        return "the 10,000-page book lost chapters or text";
    }
    if (perf) {
        perf->setNativeGauge("stress.book_pages", (codepoints + core::kSyntheticCharsPerPage - 1) /
                                                      core::kSyntheticCharsPerPage);
        perf->setNativeGauge("stress.book_blocks", static_cast<long long>(store.manifest().blockCount));
    }
    *notes << QString("10,000-page book: %1 chapters, %2 blocks, written in %3 ms, CRC verified in %4 ms")
                  .arg(store.manifest().chapterCount).arg(store.manifest().blockCount)
                  .arg(writeMs).arg(verifyMs);
    const QString err = stressPositions(store, perf, notes);
    store.close();
    return err;
}

class StressCase : public SelfTestCase
{
public:
    explicit StressCase(PerfProbe *perf) : m_perf(perf) {}

    QString id() const { return "stress"; }
    QString englishName() const { return "Native renderer stress (synthetic books)"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Native stress test"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Builds synthetic books (10,000 pages, a 640 KiB paragraph, Vietnamese and bidi text, damaged files) and runs 1,000 page turns, reflow cycles, 100 book switches, low-memory and cache-damage recovery. Expected to take minutes (not measured); needs the native engine, no book of yours is read.");
    }
    // 1,000 turns and the 10,000-page layout windows are slow on a phone CPU.
    int timeoutMs() const { return 1800000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-stress";
        ImportJob::removeTree(root);
        QDir().mkpath(root);
        QStringList notes;
        QString error;
        {
            const StoragePaths paths(root);
            StressBook big;
            // The turn series keep up to 1,000 samples so p50/p95 cover every turn.
            core::RenderDiag diag(1000);
            error = buildBigBook(paths, &big, m_perf, &notes);
            if (error.isEmpty()) {
                error = stressHuge(m_perf, &notes);
            }
            if (error.isEmpty()) {
                error = stressFixtures(&notes);
            }
            if (error.isEmpty()) {
                error = stressTurns(root, big, m_perf, &diag, &notes);
            }
            if (error.isEmpty()) {
                error = stressReflow(root, big, &notes);
            }
            if (error.isEmpty()) {
                StressBook small[2];
                core::SyntheticBook tiny;
                for (int i = 0; i < 2 && error.isEmpty(); ++i) {
                    if (!core::makePagesBook(20, 2, 10 + i, &tiny)) {
                        error = "the small fixture was not built";
                    } else {
                        error = makeBook(paths, tiny, &small[i]);
                    }
                }
                if (error.isEmpty()) {
                    error = stressSwitches(root, small[0], small[1], m_perf, &notes);
                }
            }
            if (error.isEmpty()) {
                error = stressRecovery(root, big, &notes);
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(core::kStatusFail, error);
        }
        const QString joined = notes.join("; ");
        // A drift check that could not read the memory is not a pass: report it as incomplete (N/A).
        if (joined.contains("INCOMPLETE")) {
            return SelfTestOutcome(core::kStatusSkipped, joined);
        }
        return SelfTestOutcome(core::kStatusPass, joined);
    }

private:
    PerfProbe *m_perf;
};

} // namespace

SelfTestCase *createStressSelfTest(PerfProbe *perfProbe)
{
    return new StressCase(perfProbe);
}

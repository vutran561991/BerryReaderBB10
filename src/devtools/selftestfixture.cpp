#include "selftestfixture.h"

#include <QtCore/QFileInfo>
#include <QtCore/QStringList>

#include "core/bookmodel.h"
#include "core/bookstate.h"
#include "platform/bbifyield.h"
#include "platform/bookrepository.h"
#include "platform/librarysourcemanager.h"
#include "platform/libraryvolumes.h"
#include "platform/queueengine.h"

using namespace berryreader::core;

namespace {

/** A queue run is bounded: three attempts plus slack, so a failing book never loops. */
const int kMaxRuns = 8;

/** The import error for a stable `state_error` or build error code ("drm", "invalid_book", ...). */
ImportError importErrorForCode(const QString &code)
{
    for (int i = int(kParseOk) + 1; i <= int(kParseErrorThread); ++i) {
        const ParseError parse = static_cast<ParseError>(i);
        if (code == QLatin1String(parseErrorName(parse))) {
            return importErrorForParse(parse);
        }
    }
    return kImportErrorInvalidBook;
}

} // namespace

FixtureImporter::FixtureImporter(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

ImportOutcome FixtureImporter::run(const QString &sourcePath, const QAtomicInt *cancel)
{
    ImportOutcome outcome;
    QStringList internalRoots;
    internalRoots << m_paths.root() << QFileInfo(m_paths.root()).canonicalFilePath();
    const LibraryVolumes volumes(internalRoots, QStringList());
    const AddBookOutcome added =
        LibrarySourceManager(m_paths, m_connection, volumes).addBookFile(sourcePath, cancel, 0);
    outcome.detail = added.detail + added.registration.detail;
    outcome.bytes = added.registration.bytes;
    outcome.parseMs = added.registration.parseMs;
    if (added.status == kSourceCancelled || added.registration.status == kRegisterCancelled) {
        outcome.status = kImportCancelled;
        return outcome;
    }
    if (added.status == kSourceUnsupported) {
        outcome.error = kImportErrorUnsupportedFormat;
        return outcome;
    }
    if (added.status == kSourceAlreadyKnown) {
        outcome.status = kImportDuplicate;
        return outcome;
    }
    if (added.status != kSourceAdded) {
        outcome.error = kImportErrorDatabase;
        return outcome;
    }
    const QString bookId = added.registration.bookId;
    if (added.registration.status == kRegisteredDuplicate ||
        added.registration.status == kRegisteredRelinked ||
        added.registration.status == kRegisteredUpdated) {
        outcome.status = kImportDuplicate;
        return outcome;
    }
    if (bookId.isEmpty()) {
        outcome.error = kImportErrorDatabase;
        return outcome;
    }
    outcome.bookId = bookId;

    // The queue builds the book exactly as ProcessingWorker does, without a thread, until this
    // book has left QUEUED/PROCESSING (a failed run is retried by the engine up to 3 attempts).
    QString errorCode;
    for (int run = 0; run < kMaxRuns; ++run) {
        BookRepository books(m_connection);
        BookRecord book;
        bool found = false;
        QString error;
        if (!books.findById(bookId, &found, &book, &error) || !found) {
            outcome.error = kImportErrorDatabase;
            outcome.detail = "book lookup: " + error;
            return outcome;
        }
        if (book.state == kBookReady) {
            outcome.status = kImportDone;
            return outcome;
        }
        if (book.state == kBookFailed) {
            outcome.error = importErrorForCode(book.stateError.isEmpty() ? errorCode : book.stateError);
            outcome.detail = "FAILED: " + book.stateError + " " + errorCode;
            return outcome;
        }
        QueueEngine engine(m_paths, m_connection);
        QueueJob job;
        bool hasJob = false;
        if (!engine.nextRunnable(&job, &hasJob, &error) || !hasJob) {
            outcome.error = kImportErrorDatabase;
            outcome.detail = "no runnable job for the book: " + error;
            return outcome;
        }
        if (!engine.markStarted(&job, &error)) {
            outcome.error = kImportErrorDatabase;
            outcome.detail = "markStarted: " + error;
            return outcome;
        }
        BbifPauseSink sink;
        const JobRunResult result = engine.runBuild(job, &sink, 0);
        if (!result.errorCode.isEmpty()) {
            errorCode = result.errorCode;
        }
        if (!engine.finish(job, result, true, &error)) {
            outcome.error = kImportErrorDatabase;
            outcome.detail = "finish: " + error;
            return outcome;
        }
    }
    outcome.error = kImportErrorDatabase;
    outcome.detail = "the book did not leave the queue after " + QString::number(kMaxRuns) + " runs";
    return outcome;
}

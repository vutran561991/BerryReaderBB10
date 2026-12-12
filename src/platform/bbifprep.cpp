#include "bbifprep.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include "bbifaudit.h"
#include "bbifstore.h"
#include "bbifyield.h"
#include "booksourceresolver.h"
#include "bookrepository.h"
#include "core/bbifformat.h"
#include "core/generationcommit.h"
#include "core/queuerecovery.h"
#include "faultinject.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

BbifDigests toCoreDigests(const BookDigests &stored)
{
    BbifDigests digests;
    digests.manifest = stored.manifest.toStdString();
    digests.index = stored.index.toStdString();
    digests.styles = stored.styles.toStdString();
    digests.toc = stored.toc.toStdString();
    return digests;
}

BookDigests toBookDigests(const BbifDigests &digests)
{
    BookDigests stored;
    stored.manifest = QString::fromStdString(digests.manifest);
    stored.index = QString::fromStdString(digests.index);
    stored.styles = QString::fromStdString(digests.styles);
    stored.toc = QString::fromStdString(digests.toc);
    return stored;
}

void failPrep(BbifPrepOutcome *out, ImportError err, const QString &detail)
{
    out->status = kImportFailed;
    out->error = err;
    out->detail = detail;
}

/**
 * The real effects of committing a freshly built generation: validation opens it and runs the full
 * CRC check once (at build time only), the switch is one SQLite update, and the older generations
 * are removed only after that update succeeded.
 */
class PrepCommit : public IGenerationCommit
{
public:
    PrepCommit(const StoragePaths &paths, BookRepository *books, const QString &connection,
               const QString &bookId, const QString &generation, const BbifDigests &digests,
               const QAtomicInt *cancel, IBbifProgressSink *sink, bool bookIsOpen,
               IActivationStep *step)
        : m_paths(paths), m_books(books), m_connection(connection), m_bookId(bookId)
        , m_generation(generation), m_digests(digests), m_cancel(cancel), m_sink(sink)
        , m_bookIsOpen(bookIsOpen), m_step(step) {}

    // A yield point before validation and again before the switch: a paused build waits here
    // with the new generation on disk and unreferenced (a kill now leaves the old one active).
    bool cancelled() { return bbifStopped(m_cancel, m_sink); }

    // The new generation sits in shared storage (untrusted): the full audit (walk, caps, no
    // symlink, digests of the four small files against what the builder wrote, structure,
    // resources against the manifest, every CRC) runs before it can become active.
    bool validateNew()
    {
        const BbifAuditResult audit = BbifFolderAudit(m_paths).audit(
            m_bookId, m_generation, m_digests, kBbifAuditFull, m_cancel);
        if (!audit.ok()) {
            m_error = QString("%1 (%2): %3").arg(QLatin1String(bbifErrorName(audit.error)),
                                                  audit.which, audit.detail);
        }
        return audit.ok();
    }

    // One transaction: the generation pointer and its digests change together, so an open never
    // sees an active generation without the digests that vouch for it.
    bool activate()
    {
        if (BR_FAULT(kFaultBeforeDb)) {
            m_error = "injected stop before the database update";
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (!db.transaction()) {
            m_error = "cannot start a transaction: " + db.lastError().text();
            return false;
        }
        bool ok = m_books->updateNativeGeneration(m_bookId, static_cast<int>(kBbifVersion),
                                                  m_generation, &m_error) &&
                  m_books->updateDigests(m_bookId, toBookDigests(m_digests), &m_error);
        if (ok && m_step) {
            ok = m_step->apply(m_bookId, m_generation, &m_error);
        }
        if (ok && BR_FAULT(kFaultInDbTransaction)) {
            m_error = "injected stop inside the activation transaction";
            ok = false;   // rolled back below, like a kill before COMMIT
        }
        if (ok && !db.commit()) {
            m_error = "commit failed: " + db.lastError().text();
            ok = false;
        }
        if (!ok) {
            db.rollback();
        }
        return ok;
    }

    void discardNew()
    {
        ImportJob::removeTree(m_paths.optimizedGenerationDirectory(m_bookId, m_generation));
    }

    void pruneOthers()
    {
        sweepBookGenerations(m_paths, m_bookId, m_generation, std::set<std::string>(),
                             m_bookIsOpen);
    }

    const QString &error() const { return m_error; }

private:
    StoragePaths m_paths;
    BookRepository *m_books;
    QString m_connection;
    QString m_bookId;
    QString m_generation;
    BbifDigests m_digests;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
    bool m_bookIsOpen;
    IActivationStep *m_step;
    QString m_error;
};

} // namespace

int sweepBookGenerations(const StoragePaths &paths, const QString &bookId,
                         const QString &activeGeneration,
                         const std::set<std::string> &liveJobGenerations, bool bookIsOpen,
                         QStringList *removed)
{
    const QString optDir = paths.optimizedDirectory(bookId);
    if (optDir.isEmpty()) {
        return 0;
    }
    std::vector<std::string> onDisk;
    const QFileInfoList entries = QDir(optDir).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (int i = 0; i < entries.size(); ++i) {
        // Names read back from disk: UTF-8 both ways, so a foreign non-ASCII folder keeps its name.
        const QByteArray name = entries.at(i).fileName().toUtf8();
        onDisk.push_back(std::string(name.constData(), static_cast<std::size_t>(name.size())));
    }
    const GenerationSweep plan = planGenerationSweep(activeGeneration.toStdString(), onDisk,
                                                     liveJobGenerations, bookIsOpen);
    if (plan.blocked) {
        return 0;
    }
    int count = 0;
    for (std::size_t i = 0; i < plan.toRemove.size(); ++i) {
        const QString name = QString::fromUtf8(plan.toRemove[i].data(),
                                               static_cast<int>(plan.toRemove[i].size()));
        if (ImportJob::removeTree(optDir + "/" + name)) {
            ++count;
            if (removed) {
                removed->append(name);
            }
        }
    }
    return count;
}

BbifPreparationService::BbifPreparationService(const StoragePaths &paths,
                                               const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

BbifPrepOutcome BbifPreparationService::ensurePrepared(const QString &bookId,
                                                       const QAtomicInt *cancel,
                                                       IBbifProgressSink *sink,
                                                       bool verifyFull,
                                                       bool bookIsOpen)
{
    BbifPrepOutcome outcome;
    BookRepository books(m_connection);
    BookRecord book;
    bool found = false;
    QString error;
    if (!books.findById(bookId, &found, &book, &error)) {
        failPrep(&outcome, kImportErrorDatabase, "book lookup: " + error);
        return outcome;
    }
    if (!found) {
        failPrep(&outcome, kImportErrorNoSuchBook, "no such book: " + bookId);
        return outcome;
    }

    if (book.nativeFormatVersion == static_cast<int>(kBbifVersion) &&
        !book.activeGeneration.isEmpty()) {
        // The generation is in shared storage, so it is untrusted: every open audits it (walk,
        // caps, no symlink, SHA-256 of the four small files against the private DB, structure,
        // resources against the manifest). The full CRC pass over every chunk runs when the
        // caller asks for it or once when a generation is built, not on each open. A failed audit
        // falls through to the build below (the tampered folder is never read). Product code never
        // calls this: the reader opens through BbifIntegrity::check (which queues the book) and
        // only the queue worker builds; this entry point remains for the devtools fixtures.
        BookDigests stored;
        bool digestsFound = false;
        bool healthy = books.findDigests(bookId, &digestsFound, &stored, &error) && digestsFound;
        if (healthy) {
            const BbifAuditResult audit = BbifFolderAudit(m_paths).audit(
                bookId, book.activeGeneration, toCoreDigests(stored),
                verifyFull ? kBbifAuditFull : kBbifAuditQuick, cancel);
            outcome.verifiedFull = verifyFull;
            healthy = audit.ok();
            if (!healthy && audit.error == kBbifUnreadable &&
                audit.detail == QLatin1String("cancelled")) {
                // A cancelled audit proves nothing about the generation: report the cancel, never
                // rebuild a generation that was only not checked.
                outcome.status = kImportCancelled;
                outcome.detail = "audit cancelled";
                return outcome;
            }
            if (!healthy) {
                error = QString("%1 (%2): %3").arg(QLatin1String(bbifErrorName(audit.error)),
                                                    audit.which, audit.detail);
                qWarning() << "[bbif] active generation refused by the audit:" << error;
            }
        }
        if (healthy) {
            outcome.ready = true;
            outcome.generation = book.activeGeneration;
            return outcome;
        }
    }

    return buildGeneration(bookId, cancel, sink, bookIsOpen, 0);
}

BbifPrepOutcome BbifPreparationService::buildGeneration(const QString &bookId,
                                                        const QAtomicInt *cancel,
                                                        IBbifProgressSink *sink, bool bookIsOpen,
                                                        IActivationStep *step)
{
    BbifPrepOutcome outcome;
    BookRepository books(m_connection);
    BookRecord book;
    bool found = false;
    QString error;
    if (!books.findById(bookId, &found, &book, &error)) {
        failPrep(&outcome, kImportErrorDatabase, "book lookup: " + error);
        return outcome;
    }
    if (!found) {
        failPrep(&outcome, kImportErrorNoSuchBook, "no such book: " + bookId);
        return outcome;
    }
    // The book's file in the user's folder (or the legacy copy): a missing file is not a failure
    // of the book, it is "not available" (SD card removed) and nothing is deleted.
    const QString originalFile = BookSourceResolver(m_paths, m_connection).filePath(bookId);
    if (originalFile.isEmpty()) {
        failPrep(&outcome, kImportErrorNoOriginal, "no available file for " + bookId);
        return outcome;
    }

    const BbifBuildOutcome built = BbifBuilder(m_paths).build(
        bookId, book.format, originalFile, book.sha256, cancel, sink);
    if (built.error == kParseErrorCancelled) {
        outcome.status = kImportCancelled;
        outcome.detail = built.detail;
        return outcome;
    }
    if (built.error != kParseOk) {
        failPrep(&outcome, importErrorForParse(built.error), built.detail);
        outcome.parseError = built.error;
        return outcome;
    }

    // The new generation is staged on disk but not active yet: validate it, then switch, then
    // prune. Any failure or cancel before the switch leaves the generation that was active (and
    // every book, bookmark and position stored against it) exactly as it was.
    PrepCommit commit(m_paths, &books, m_connection, bookId, built.generation, built.digests,
                      cancel, sink, bookIsOpen, step);
    outcome.verifiedFull = true;
    switch (commitGeneration(&commit)) {
    case kGenerationCommitted:
        break;
    case kGenerationCancelled:
        outcome.status = kImportCancelled;
        outcome.detail = "cancelled before the new generation was committed";
        return outcome;
    case kGenerationInvalid:
        failPrep(&outcome, kImportErrorInvalidBook, "new BBIF generation failed validation: " + commit.error());
        return outcome;
    default:
        failPrep(&outcome, kImportErrorDatabase, "update native generation: " + commit.error());
        return outcome;
    }
    outcome.ready = true;
    outcome.rebuilt = true;
    outcome.generation = built.generation;
    outcome.digests = built.digests;
    outcome.weakerDurability = built.weakerDurability;
    return outcome;
}

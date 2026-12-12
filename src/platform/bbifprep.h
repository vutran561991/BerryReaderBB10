#ifndef BERRYREADER_PLATFORM_BBIFPREP_H
#define BERRYREADER_PLATFORM_BBIFPREP_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <set>
#include <string>

#include "bbifbuilder.h"
#include "core/importpolicy.h"
#include "storagepaths.h"

/** Outcome of BbifPreparationService::ensurePrepared(). */
struct BbifPrepOutcome {
    BbifPrepOutcome()
        : status(berryreader::core::kImportDone)
        , error(berryreader::core::kImportErrorNone)
        , parseError(berryreader::core::kParseOk)
        , ready(false)
        , rebuilt(false)
        , verifiedFull(false)
        , weakerDurability(false)
    {
    }

    berryreader::core::ImportStatus status;
    berryreader::core::ImportError error;
    /**
     * The builder's own error when the build failed (kParseOk otherwise). `error` merges
     * kParseErrorNoContent into kImportErrorInvalidBook; the reader needs the difference
     * (core::readingErrorForPrepFail).
     */
    berryreader::core::ParseError parseError;
    bool ready;
    bool rebuilt;
    /** True when a full CRC pass over the generation ran during this call (see ensurePrepared()). */
    bool verifiedFull;
    QString generation;
    QString detail;
    /** Digests of the generation that was just built (empty when nothing was built). */
    berryreader::core::BbifDigests digests;
    /** True when the commit ran with the weaker durability guarantee (no directory fsync). */
    bool weakerDurability;
};

/**
 * Extra work that must happen in the SAME database transaction as the switch of the active
 * generation (the queue writes the chapter and TOC rows, the state READY and the
 * attempt count there). Runs after `books.native_format_version`, `active_generation` and the digests
 * were written, inside the open transaction; a failure rolls everything back and the new generation is
 * discarded (the old one stays active).
 */
class IActivationStep
{
public:
    virtual ~IActivationStep() {}
    /**
     * @param generation the new generation, already renamed to its final folder
     * @param error      receives the reason on failure (may be null)
     * @return false to refuse the activation (stale job, bad rows, database error)
     */
    virtual bool apply(const QString &bookId, const QString &generation, QString *error) = 0;
};

/**
 * Removes the generation folders of one book that nothing needs (replaces the
 * old "remove every folder except the active one"). Kept: the active generation and every
 * generation in `liveJobGenerations`. Nothing is removed when the book is open in the reader, or
 * when `activeGeneration` is set but its folder is missing (the book must never be left without
 * its active generation). Names that are not valid generation ids are never touched. Pure
 * decision: core::planGenerationSweep.
 * @param removed optional: receives the names of the folders that were removed
 * @return the number of folders removed
 */
int sweepBookGenerations(const StoragePaths &paths, const QString &bookId,
                         const QString &activeGeneration,
                         const std::set<std::string> &liveJobGenerations, bool bookIsOpen,
                         QStringList *removed = 0);

/**
 * Minimal on-demand BBIF preparation adapter.
 * Ensures an existing READY book has a valid active BBIF generation on disk, building one
 * from `original/` when missing, outdated, or corrupted. Does NOT implement a bulk queue
 * or thermal/CPU governor (those belong to the processing queue).
 *
 * Blocking I/O and SQLite work: call from a worker thread only (connection must belong to
 * the calling thread).
 */
class BbifPreparationService
{
public:
    BbifPreparationService(const StoragePaths &paths, const QString &connectionName);

    /**
     * Ensures `bookId` has a valid BBIF generation at `kBbifVersion`.
     * @param verifyFull when true, runs full CRC verification on an existing generation and
     *                   rebuilds transparently if any chunk or index record is corrupted. The
     *                   normal open path passes false: a healthy book is then opened without the
     *                   full pass (BbifPrepOutcome::verifiedFull stays false).
     *
     * A newly built generation is validated (open + full CRC) before it replaces the active one,
     * and the older generations are pruned only after the switch was stored. If validation fails,
     * the call is cancelled before the switch, or the switch cannot be stored, the new generation
     * is removed and the one that was active stays active and keeps opening.
     *
     * @param sink optional pause-in-place hook: the build and the commit wait at their
     *             yield points while it is paused and stop when it is cancelled
     * @param bookIsOpen true when the reader has this book open: the older generations are then
     *             kept (sweepBookGenerations).
     *
     * Not a product entry: the reader opens through BbifIntegrity::check and
     * never builds; only the queue worker builds (buildGeneration). This call remains for the
     * devtools fixtures that prepare a book without the queue. A cancelled audit returns
     * kImportCancelled (the generation was not checked, so it is not rebuilt).
     */
    BbifPrepOutcome ensurePrepared(const QString &bookId, const QAtomicInt *cancel,
                                   IBbifProgressSink *sink = 0, bool verifyFull = false,
                                   bool bookIsOpen = false);

    /**
     * Builds a NEW generation of `bookId` from the book's file, validates it, activates it and
     * removes the older generations (the second half of ensurePrepared, without the "already healthy"
     * shortcut). This is the one build entry the queue worker uses: the reader never
     * calls it. `step` (may be null) runs inside the activation transaction.
     * @param bookIsOpen true when the reader has the book open: older generations are then kept
     */
    BbifPrepOutcome buildGeneration(const QString &bookId, const QAtomicInt *cancel,
                                    IBbifProgressSink *sink, bool bookIsOpen,
                                    IActivationStep *step);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

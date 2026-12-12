#ifndef BERRYREADER_PLATFORM_BBIFBUILDER_H
#define BERRYREADER_PLATFORM_BBIFBUILDER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include <string>
#include <vector>

#include "core/bbifvalidate.h"
#include "core/bookmodel.h"
#include "storagepaths.h"

/** Cooperative progress snapshot emitted by BbifBuilder for its background consumers. */
struct BbifCheckpoint {
    BbifCheckpoint() : chapterIndex(0), totalChapters(0), bytesProcessed(0), percent(0) {}

    int chapterIndex;
    int totalChapters;
    qint64 bytesProcessed;
    int percent;
};

/**
 * Cancellable progress & yield hook consumed by background workers.
 * All callbacks happen on the builder's worker thread.
 */
class IBbifProgressSink
{
public:
    virtual ~IBbifProgressSink() {}

    /** Reports progress between chapters/blocks. */
    virtual void onProgress(const BbifCheckpoint &checkpoint) = 0;

    /**
     * Yield point (pause in place). The builder calls it between extraction
     * entries, resources, chunks, chapters and before validation and the durable steps. An
     * implementation that is paused blocks here, keeping the staging folder and every open file,
     * and returns when the build is resumed or cancelled. Returns true to go on, false when the
     * build must stop (the sink was cancelled, or `cancel` is set); a stop is a cancel and the
     * builder then removes its staging. The default never blocks. See BbifPauseSink.
     * @param cancel the caller's cancel flag (may be null)
     */
    virtual bool waitIfPaused(const QAtomicInt *cancel)
    {
        return !(cancel && int(*cancel) != 0);
    }
    /**
     * Non-blocking: true when the sink was cancelled (never waits, even while paused). The builder
     * asks it after a durable-commit failure, so a stop that interrupted the fsync steps is reported
     * as the cancel it is and not as "commit failed".
     */
    virtual bool stopRequested() const { return false; }
};

/** Outcome of BbifBuilder::build(). */
struct BbifBuildOutcome {
    BbifBuildOutcome()
        : error(berryreader::core::kParseOk)
        , chapters(0)
        , blocks(0)
        , resources(0)
        , ms(-1)
        , weakerDurability(false)
    {
    }

    berryreader::core::ParseError error;
    QString generation;
    QString detail;
    int chapters;
    unsigned long blocks;
    int resources;
    qint64 ms;
    std::vector<std::string> warnings;
    /**
     * SHA-256 of manifest.json, content.idx, styles.bin and toc.json as written;
     * empty unless the build succeeded. The caller stores them in the private database in the
     * same transaction as the activation.
     */
    berryreader::core::BbifDigests digests;
    /** True when a directory fsync was skipped or unsupported (the weaker guarantee). */
    bool weakerDurability;
};

/**
 * Converts a stored original book (EPUB, MOBI/AZW3/PRC, or TXT) into an immutable staged
 * BBIF generation under `<shared>/BBIF/<bookId>/<generation>/` via `<shared>/BBIF/.staging/<bookId>/` (StoragePaths).
 * Original files and legacy `content/` are never modified.
 *
 * The build can pause in place (the sink blocks at a yield point and the staging
 * stays; only a failure or a cancel removes it); it checks free space first; it computes the four
 * digests; and the generation is committed durably (fsync files, fsync directories, rename, fsync
 * the parent: core::runDurableCommit). The caller then validates and activates it
 * (core::commitGeneration); a kill before that leaves an unreferenced folder that the startup
 * sweep removes.
 *
 * Blocking I/O and CPU work: refuses to run on the UI thread.
 */
class BbifBuilder
{
public:
    explicit BbifBuilder(const StoragePaths &paths);

    /**
     * Builds a new BBIF generation from `originalFile` for `bookId`.
     * @param sourceSha256 stored hex SHA-256 of the original (recorded in manifest.json)
     * @param cancel       non-zero cancels cleanly and removes staging (may be null)
     * @param sink         optional progress/pause hook (may be null); a paused sink
     *                     blocks the build in place, a sink that stops it counts as a cancel
     */
    BbifBuildOutcome build(const QString &bookId, const QString &format,
                           const QString &originalFile, const QString &sourceSha256,
                           const QAtomicInt *cancel, IBbifProgressSink *sink = 0) const;

    /** Generates a valid unique generation identifier (e.g. "g1-<16hex>"). */
    static QString newGenerationId();

private:
    StoragePaths m_paths;
};

#endif

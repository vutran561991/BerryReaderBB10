// Layout-only parts of the stress self-test: the cost of loading and laying
// out a chunk window at the beginning, middle and end of a 10,000-page book, a paragraph of more
// than 512 KiB, and the synthetic fixtures (Vietnamese + bidi, chunk boundary, image heavy,
// corrupted BBIF). Uses the same TextLayout + Paginator the engine uses, without the worker pool.
#include "selfteststressparts.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>

#include <vector>

#include "core/bbifformat.h"
#include "core/bbifreader.h"
#include "core/bbifwriter.h"
#include "core/paginator.h"
#include "core/readercommand.h"
#include "core/syntheticbook.h"
#include "core/textlayout.h"
#include "platform/bbifstore.h"
#include "platform/harfbuzzshaper.h"
#include "platform/icutextanalyzer.h"
#include "platform/perfprobe.h"

namespace core = berryreader::core;

namespace {

/** The shaper, analysers and layout engine of the reader. */
struct LayoutRig {
    LayoutRig()
        : shaper((QCoreApplication::applicationDirPath() + "/assets/fonts").toUtf8().constData())
        , layout(&bidi, &breaker, &shaper)
    {
        core::ReaderStyle style;
        style.paged = true;
        config = core::makeLayoutConfig("literata", style, 600, 800);
    }
    HarfBuzzShaper shaper;
    IcuBidiAnalyzer bidi;
    IcuLineBreakAnalyzer breaker;
    core::TextLayout layout;
    core::LayoutConfig config;
};

/**
 * Reads the chunk that holds `blockId`, lays it out and paginates it. @return microseconds, or -1
 * when a step failed. `pagesOut` (optional) receives the page count.
 */
long long windowMicros(const core::BbifReader &reader, LayoutRig *rig, unsigned long blockId,
                       std::size_t *pagesOut)
{
    QElapsedTimer clock;
    clock.start();
    core::BbifIndexRecord rec;
    core::BbifChunkHeader header;
    std::vector<core::BbifBlockData> blocks;
    if (!reader.readIndexRecord(blockId, &rec) ||
        !reader.readChunkAt(rec.chunkFileOffset, &header, &blocks) || blocks.empty()) {
        return -1;
    }
    std::vector<unsigned long> chunkIds(blocks.size(), rec.chunkId);
    std::vector<unsigned long> cum(blocks.size(), 0);
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        core::BbifIndexRecord r;
        if (!reader.readIndexRecord(blocks[i].blockId, &r)) {
            return -1;
        }
        cum[i] = r.cumCodepoints;
    }
    std::vector<core::LayoutBlock> laid;
    if (!rig->layout.layoutChunkWindow(blocks, chunkIds, cum, reader.styles(), rig->config, &laid)) {
        return -1;
    }
    core::Paginator paginator;
    std::vector<core::PageSlice> pages;
    paginator.buildPages(laid, rig->config, &pages);
    if (pages.empty()) {
        return -1;
    }
    if (pagesOut) {
        *pagesOut = pages.size();
    }
    return micros(clock);
}

struct PositionTiming {
    long long coldP50;
    long long warmP50;
    long long warmP95;
};

/** Three different windows (cold) and eight repeats of the first (warm) from `firstBlock`. */
bool timePosition(const core::BbifReader &reader, LayoutRig *rig, unsigned long firstBlock,
                  unsigned long step, PositionTiming *out)
{
    std::vector<long long> cold;
    std::vector<long long> warm;
    for (unsigned long i = 0; i < 3; ++i) {
        const long long us = windowMicros(reader, rig, firstBlock + i * step, 0);
        if (us < 0) {
            return false;
        }
        cold.push_back(us);
    }
    for (int i = 0; i < 8; ++i) {
        const long long us = windowMicros(reader, rig, firstBlock, 0);
        if (us < 0) {
            return false;
        }
        warm.push_back(us);
    }
    out->coldP50 = core::nearestRankPercentile(cold, 50);
    out->warmP50 = core::nearestRankPercentile(warm, 50);
    out->warmP95 = core::nearestRankPercentile(warm, 95);
    return true;
}

} // namespace

QString stressPositions(const BbifStore &store, PerfProbe *perf, QStringList *notes)
{
    LayoutRig rig;
    const core::BbifReader &reader = store.reader();
    const unsigned long total = reader.contentHeader().totalBlocks;
    const unsigned long step = 80;  // about one chunk of blocks
    if (total < 6 * step) {
        return "the synthetic book is too small for the position check";
    }
    PositionTiming begin;
    PositionTiming middle;
    PositionTiming end;
    if (!timePosition(reader, &rig, 0, step, &begin) ||
        !timePosition(reader, &rig, total / 2, step, &middle) ||
        !timePosition(reader, &rig, total - 3 * step - 1, step, &end)) {
        return "a window at the beginning, middle or end could not be laid out";
    }
    if (perf) {
        perf->recordNativeSample("stress.window_begin_ms", begin.warmP50 / 1000);
        perf->recordNativeSample("stress.window_middle_ms", middle.warmP50 / 1000);
        perf->recordNativeSample("stress.window_end_ms", end.warmP50 / 1000);
    }
    // At most 20% slower than the start, unless the difference is within a provisional 25 ms timer-noise
    // allowance (provisional, to be confirmed on the Passport). Warm p50 and p95, cold p50.
    const long long kNoiseMicros = 25000;
    if (!core::degradationWithin(begin.warmP50, end.warmP50, 20, kNoiseMicros) ||
        !core::degradationWithin(begin.warmP50, middle.warmP50, 20, kNoiseMicros) ||
        !core::degradationWithin(begin.warmP95, end.warmP95, 20, kNoiseMicros) ||
        !core::degradationWithin(begin.warmP95, middle.warmP95, 20, kNoiseMicros) ||
        !core::degradationWithin(begin.coldP50, end.coldP50, 20, kNoiseMicros) ||
        !core::degradationWithin(begin.coldP50, middle.coldP50, 20, kNoiseMicros)) {
        return QString("window cost grows with the position: warm p50 begin/middle/end %1/%2/%3 us, "
                       "cold p50 %4/%5/%6 us")
            .arg(begin.warmP50).arg(middle.warmP50).arg(end.warmP50)
            .arg(begin.coldP50).arg(middle.coldP50).arg(end.coldP50);
    }
    *notes << QString("window begin/middle/end warm p50 %1/%2/%3 ms (p95 %4/%5/%6), cold p50 %7/%8/%9 ms")
                  .arg(begin.warmP50 / 1000).arg(middle.warmP50 / 1000).arg(end.warmP50 / 1000)
                  .arg(begin.warmP95 / 1000).arg(middle.warmP95 / 1000).arg(end.warmP95 / 1000)
                  .arg(begin.coldP50 / 1000).arg(middle.coldP50 / 1000).arg(end.coldP50 / 1000);
    return QString();
}

QString stressHuge(PerfProbe *perf, QStringList *notes)
{
    core::SyntheticBook book;
    if (!core::makeHugeParagraphBook(640 * 1024, 7, &book) || book.totalBytes < 512 * 1024) {
        return "the huge paragraph fixture is smaller than 512 KiB";
    }
    core::BbifMemorySink sink;
    core::SyntheticWriteStats stats;
    if (!core::writeSyntheticBook(book, &sink, &stats)) {
        return "the huge paragraph could not be written";
    }
    core::BbifMemorySource content(sink.contentBin);
    core::BbifMemorySource index(sink.contentIdx);
    core::BbifReader reader;
    if (!reader.open(&content, &index, &sink.stylesBin[0], sink.stylesBin.size()) ||
        !reader.verifyAllIntegrity()) {
        return "the huge paragraph BBIF does not open or verify";
    }
    // The writer splits it into slices of at most kMaxBlockTextBytes that carry the continuation flag.
    unsigned long continuations = 0;
    unsigned long codepoints = 0;
    for (unsigned long b = 0; b < stats.blocks; ++b) {
        core::BbifBlockData block;
        if (!reader.readBlock(b, &block) || block.text.size() > core::kMaxBlockTextBytes) {
            return "a slice of the huge paragraph is unreadable or over the block limit";
        }
        continuations += (block.flags & core::kBlockContinuation) ? 1 : 0;
        codepoints += block.codepointCount;
    }
    if (continuations < 18 || codepoints != book.totalCodepoints) {
        return QString("the huge paragraph lost text: %1 continuation slices, %2 of %3 code points")
            .arg(continuations).arg(codepoints).arg(book.totalCodepoints);
    }
    LayoutRig rig;
    std::size_t pages = 0;
    const long long us = windowMicros(reader, &rig, stats.blocks / 2, &pages);
    if (us < 0 || pages == 0) {
        return "a window inside the huge paragraph could not be laid out";
    }
    if (perf) {
        perf->recordNativeSample("stress.huge_window_ms", us / 1000);
    }
    *notes << QString("huge paragraph %1 KiB: %2 slices, no text lost, window of %3 pages in %4 ms")
                  .arg(book.totalBytes / 1024).arg(continuations + 1).arg(pages).arg(us / 1000);
    return QString();
}

namespace {

/** Lays out the whole image fixture with its declared sizes; every image must fit the page. */
QString imagesFit(const core::BbifReader &reader, LayoutRig *rig, unsigned long blocks,
                  const std::vector<core::SyntheticImageSize> &sizes)
{
    std::vector<core::LayoutResourceSize> declared;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        declared.push_back(core::LayoutResourceSize(sizes[i].resourceId, sizes[i].width,
                                                    sizes[i].height));
    }
    rig->layout.setResourceSizes(declared);
    std::vector<core::BbifBlockData> all(blocks);
    std::vector<unsigned long> chunkIds(blocks, 0);
    std::vector<unsigned long> cum(blocks, 0);
    for (unsigned long b = 0; b < blocks; ++b) {
        core::BbifIndexRecord rec;
        if (!reader.readBlock(b, &all[b]) || !reader.readIndexRecord(b, &rec)) {
            return "image fixture: a block is unreadable";
        }
        chunkIds[b] = rec.chunkId;
        cum[b] = rec.cumCodepoints;
    }
    std::vector<core::LayoutBlock> laid;
    const bool ok = rig->layout.layoutChunkWindow(all, chunkIds, cum, reader.styles(), rig->config,
                                                  &laid);
    rig->layout.setResourceSizes(std::vector<core::LayoutResourceSize>());
    if (!ok) {
        return "image fixture: layout failed";
    }
    std::size_t images = 0;
    for (std::size_t i = 0; i < laid.size(); ++i) {
        for (std::size_t l = 0; l < laid[i].lines.size(); ++l) {
            const core::LayoutLine &line = laid[i].lines[l];
            if (!line.isImage) {
                continue;
            }
            ++images;
            if (line.imageWidthPx > rig->config.contentWidth() ||
                line.imageHeightPx > rig->config.contentHeight()) {
                return "image fixture: an oversized image is not scaled to the page";
            }
        }
    }
    return images == sizes.size() ? QString() : QString("image fixture: an image block was lost");
}

} // namespace

QString stressFixtures(QStringList *notes)
{
    LayoutRig rig;
    core::SyntheticBook books[3];
    core::makeVietnameseBidiBook(3, &books[0]);
    core::makeChunkBoundaryBook(4, &books[1]);
    std::vector<core::SyntheticImageSize> sizes;
    if (!core::makeImageHeavyBook(40, 5, &books[2], &sizes) || sizes.size() != 40) {
        return "the image-heavy fixture was not built";
    }
    unsigned long boundaries = 0;
    unsigned long windows = 0;
    for (int i = 0; i < 3; ++i) {
        core::BbifMemorySink sink;
        core::SyntheticWriteStats stats;
        if (!core::writeSyntheticBook(books[i], &sink, &stats)) {
            return QString("fixture %1 could not be written").arg(i + 1);
        }
        core::BbifMemorySource content(sink.contentBin);
        core::BbifMemorySource index(sink.contentIdx);
        core::BbifReader reader;
        if (!reader.open(&content, &index, &sink.stylesBin[0], sink.stylesBin.size()) ||
            !reader.verifyAllIntegrity()) {
            return QString("fixture %1 does not verify").arg(i + 1);
        }
        unsigned long lastChunk = 0xFFFFFFFFUL;
        for (unsigned long b = 0; b < stats.blocks; ++b) {
            core::BbifIndexRecord rec;
            if (!reader.readIndexRecord(b, &rec)) {
                return QString("fixture %1: block %2 is unreadable").arg(i + 1).arg(b);
            }
            if (rec.chunkId == lastChunk) {
                continue;
            }
            lastChunk = rec.chunkId;
            core::BbifBlockData block;
            // A continuation slice that opens a chunk: a paragraph cut by the chunk boundary.
            if (i == 1 && b > 0 && reader.readBlock(b, &block) &&
                (block.flags & core::kBlockContinuation)) {
                ++boundaries;
            }
            // One window per chunk lays out cleanly (Vietnamese marks, bidi runs, split paragraphs).
            if (windowMicros(reader, &rig, b, 0) < 0) {
                return QString("fixture %1: the window of chunk %2 could not be laid out")
                    .arg(i + 1).arg(rec.chunkId);
            }
            ++windows;
        }
        if (i == 2) {
            const QString err = imagesFit(reader, &rig, stats.blocks, sizes);
            if (!err.isEmpty()) {
                return err;
            }
        }
    }
    if (boundaries == 0) {
        return "the chunk-boundary fixture has no paragraph cut by a chunk boundary";
    }

    // Malformed BBIF: every kind of damage must be refused when opening or verifying.
    const core::SyntheticCorruption kinds[] = { core::kCorruptContentByte, core::kCorruptIndexByte,
                                                core::kCorruptContentMagic,
                                                core::kCorruptContentTruncate };
    for (int k = 0; k < 4; ++k) {
        core::BbifMemorySink sink;
        if (!core::writeSyntheticBook(books[0], &sink, 0) || !core::corruptBbif(&sink, kinds[k])) {
            return QString("corruption kind %1 could not be applied").arg(k + 1);
        }
        core::BbifMemorySource content(sink.contentBin);
        core::BbifMemorySource index(sink.contentIdx);
        core::BbifReader reader;
        if (reader.open(&content, &index, &sink.stylesBin[0], sink.stylesBin.size()) &&
            reader.verifyAllIntegrity()) {
            return QString("corruption kind %1 was not detected").arg(k + 1);
        }
    }
    *notes << QString("fixtures: %1 chunk windows (Vietnamese + bidi, chunk boundary, images) laid out, "
                      "%2 paragraph(s) cut by a chunk boundary, 40 oversized images scaled, 4 corruption kinds detected")
                  .arg(windows).arg(boundaries);
    return QString();
}

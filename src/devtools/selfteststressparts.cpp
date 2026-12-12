// Engine-driven parts of the stress self-test: 1,000 page turns with a memory
// drift check, reflow cycles with an anchor parity check, 100 book switches, low-memory recovery
// and L3 layout cache corruption. Everything runs through the same NativeWorkerPool and
// NativeReaderEngine as the reader, on a synthetic book in a scratch storage root.
#include "selfteststressparts.h"

#include <QtCore/QDir>
#include <QtCore/QFile>

#include "core/cachebudget.h"
#include "core/renderscheduler.h"
#include "platform/layoutdiskcache.h"
#include "platform/perfprobe.h"
#include "platform/storagepaths.h"

namespace core = berryreader::core;

namespace {

const int kOpenTimeoutMs = 180000;
const int kStepTimeoutMs = 60000;
const long long kDriftLimitBytes = 10LL * 1024 * 1024;

QString num(long long v)
{
    return QString::number(v);
}

/** Every cache category stays at or under its cap. */
QString checkCaps(const StressRig &rig)
{
    for (int c = 0; c < core::kCacheCategoryCount; ++c) {
        const core::CacheCategory cat = static_cast<core::CacheCategory>(c);
        if (rig.engine.cacheUsedBytes(cat) > rig.engine.cacheLimitBytes(cat)) {
            return QString("cache category %1 is over its cap").arg(c);
        }
    }
    return QString();
}

/** True when `a` is not after `b` and lies at most a few blocks before it in the same chapter. */
bool atOrJustBefore(const StressFrameSink::Frame &a, const StressFrameSink::Frame &b)
{
    if (a.spine != b.spine || a.blockId > b.blockId) {
        return false;
    }
    if (a.blockId == b.blockId && a.codepoint > b.codepoint) {
        return false;
    }
    return b.blockId - a.blockId <= 3;
}

bool sameAnchor(const StressFrameSink::Frame &a, const StressFrameSink::Frame &b)
{
    return a.spine == b.spine && a.blockId == b.blockId && a.codepoint == b.codepoint &&
           a.pages == b.pages;
}

} // namespace

QString stressTurns(const QString &root, const StressBook &big, PerfProbe *perf,
                    core::RenderDiag *diag, QStringList *notes)
{
    StressRig rig(root, 600, 800);
    QElapsedTimer opened;
    opened.start();
    if (!rig.open(big, kOpenTimeoutMs)) {
        return "the 10,000-page book did not open";
    }
    const long long coldMs = micros(opened) / 1000;
    diag->addSample("stress.open_cold_ms", coldMs);
    if (!rig.idle(kOpenTimeoutMs)) {
        return "the worker did not become idle after open";
    }
    const StressFrameSink::Frame first = rig.sink.last();
    if (first.generation != big.generation || first.pages < 1) {
        return "the first frame does not belong to the opened book";
    }
    if (!rig.applyStyle(styleMap(20, "sepia", true), kOpenTimeoutMs)) {
        return "page mode could not be set";
    }

    const int kTurns = 1000;
    const int kWarm = 100;
    long long memWarm = -1;
    for (int i = 0; i < kTurns; ++i) {
        const long long us = rig.timedMove(1, kStepTimeoutMs);
        if (us < 0) {
            return QString("page turn %1 produced no frame").arg(i + 1);
        }
        diag->addSample("stress.turn_ms", us / 1000);
        if (perf) {
            perf->recordNativeSample("stress.turn_ms", us / 1000);
        }
        // The turn itself is timed; speculative preloads finish before the next turn.
        if (!rig.idle(kStepTimeoutMs)) {
            return "the worker did not become idle after a page turn";
        }
        if (i + 1 == kWarm && perf) {
            memWarm = perf->processMemoryBytes();
        }
    }
    const StressFrameSink::Frame last = rig.sink.last();
    if (last.spine <= first.spine) {
        return "1,000 page turns did not move through the book";
    }
    QString capError = checkCaps(rig);
    if (!capError.isEmpty()) {
        return capError;
    }
    if (rig.engine.preloadedFrameCount() > 2) {
        return "more than two preloaded frames are kept";
    }
    core::SeriesStats stats;
    diag->seriesStats("stress.turn_ms", &stats);
    QString drift = "INCOMPLETE: memory drift not measurable";
    const long long memEnd = perf ? perf->processMemoryBytes() : -1;
    if (memWarm >= 0 && memEnd >= 0) {
        if (memEnd - memWarm > kDriftLimitBytes) {
            return QString("memory grew by %1 bytes over the last 900 turns (limit 10 MiB)")
                .arg(memEnd - memWarm);
        }
        drift = QString("drift %1 KiB over turns 100-1000").arg((memEnd - memWarm) / 1024);
        perf->setNativeGauge("stress.turn_drift_kb", (memEnd - memWarm) / 1024);
    }
    *notes << QString("open cold %1 ms, 1000 turns p50 %2 ms p95 %3 ms (chapter %4 -> %5), %6")
                  .arg(coldMs).arg(stats.p50).arg(stats.p95).arg(first.spine + 1)
                  .arg(last.spine + 1).arg(drift);
    return QString();
}

QString stressReflow(const QString &root, const StressBook &big, QStringList *notes)
{
    StressRig rig(root, 600, 800);
    if (!rig.open(big, kOpenTimeoutMs) || !rig.idle(kOpenTimeoutMs)) {
        return "reflow: the book did not open";
    }
    const QVariantMap base = styleMap(20, "sepia", true);
    if (!rig.applyStyle(base, kOpenTimeoutMs)) {
        return "reflow: page mode could not be set";
    }
    for (int i = 0; i < 5; ++i) {
        if (rig.timedMove(1, kStepTimeoutMs) < 0 || !rig.idle(kStepTimeoutMs)) {
            return "reflow: page step failed";
        }
    }
    const StressFrameSink::Frame start = rig.sink.last();

    // Font size cycle: bigger, smaller, back. The position may only move back by a page or so.
    if (!rig.applyStyle(styleMap(26, "sepia", true), kStepTimeoutMs) ||
        !rig.applyStyle(styleMap(14, "sepia", true), kStepTimeoutMs) ||
        !rig.applyStyle(base, kStepTimeoutMs)) {
        return "reflow: font cycle failed";
    }
    const StressFrameSink::Frame afterFont = rig.sink.last();
    if (!atOrJustBefore(afterFont, start)) {
        return "reflow: the position drifted after a font size cycle";
    }

    // Theme only: the geometry key does not change, so nothing may move at all.
    if (!rig.applyStyle(styleMap(20, "dark", true), kStepTimeoutMs)) {
        return "reflow: theme change failed";
    }
    const StressFrameSink::Frame dark = rig.sink.last();
    if (!sameAnchor(dark, afterFont)) {
        return "reflow: a colour-only theme change moved the page";
    }
    if (!rig.applyStyle(base, kStepTimeoutMs) || !sameAnchor(rig.sink.last(), afterFont)) {
        return "reflow: theme round trip moved the page";
    }

    // Scroll mode and back.
    if (!rig.applyStyle(styleMap(20, "sepia", false), kStepTimeoutMs) ||
        !rig.applyStyle(base, kStepTimeoutMs)) {
        return "reflow: mode cycle failed";
    }
    if (!atOrJustBefore(rig.sink.last(), afterFont)) {
        return "reflow: the position drifted after a page/scroll mode cycle";
    }
    const QString capError = checkCaps(rig);
    if (!capError.isEmpty()) {
        return capError;
    }
    *notes << QString("reflow: font/theme/mode cycles kept the anchor (chapter %1, block %2)")
                  .arg(start.spine + 1).arg(num(static_cast<long long>(start.blockId)));
    return QString();
}

QString stressSwitches(const QString &root, const StressBook &a, const StressBook &b,
                       PerfProbe *perf, QStringList *notes)
{
    StressRig rig(root, 600, 800);
    qint64 memEarly = -1;
    const int kSwitches = 100;
    for (int i = 0; i < kSwitches; ++i) {
        // No waiting between opens: a newer open makes the older queued ones stale.
        if (!rig.queueOpen((i % 2) == 0 ? a : b)) {
            return QString("switch %1 was refused by the worker queue").arg(i + 1);
        }
        if (i == 9) {
            if (!rig.idle(kOpenTimeoutMs)) {
                return "the worker did not settle after 10 switches";
            }
            memEarly = perf ? perf->processMemoryBytes() : -1;
        }
    }
    if (!rig.idle(kOpenTimeoutMs)) {
        return "the worker did not settle after 100 switches";
    }
    const StressBook &expected = ((kSwitches - 1) % 2) == 0 ? a : b;
    if (rig.sink.last().generation != expected.generation) {
        return "the last frame is not from the book opened last (a stale open got through)";
    }
    QString capError = checkCaps(rig);
    if (!capError.isEmpty()) {
        return capError;
    }
    QString drift = "INCOMPLETE: memory drift not measurable";
    const long long memEnd = perf ? perf->processMemoryBytes() : -1;
    if (memEarly >= 0 && memEnd >= 0) {
        if (memEnd - memEarly > kDriftLimitBytes) {
            return QString("memory grew by %1 bytes over 90 switches (limit 10 MiB)")
                .arg(memEnd - memEarly);
        }
        drift = QString("drift %1 KiB over switches 10-100").arg((memEnd - memEarly) / 1024);
    }
    // Closing releases the window, preload and image tiers.
    const int t = rig.session.advance();
    rig.pool.submit(new SlotCallJob(&rig.engine, "closeBook", t), core::kPrioLayoutVisible, t, 0,
                    core::kTaskKeepWhenStale);
    if (!rig.idle(kStepTimeoutMs)) {
        return "closeBook did not finish";
    }
    if (rig.engine.cacheUsedBytes(core::kCacheContent) != 0 ||
        rig.engine.cacheUsedBytes(core::kCacheLayout) != 0 ||
        rig.engine.cacheUsedBytes(core::kCacheImages) != 0 ||
        rig.engine.cacheUsedBytes(core::kCacheBuffers) != 0) {
        return "closing the book left content, layout, image or frame bytes charged";
    }
    *notes << QString("100 switches: last frame is the last book, %1 stale jobs dropped, %2, "
                      "caches empty after close")
                  .arg(num(static_cast<long long>(rig.pool.schedulerStats().droppedStale)))
                  .arg(drift);
    return QString();
}

QString stressRecovery(const QString &root, const StressBook &big, QStringList *notes)
{
    const StoragePaths paths(root);
    const LayoutDiskCache disk(paths);
    StressRig rig(root, 600, 800);
    if (!rig.open(big, kOpenTimeoutMs) || !rig.idle(kOpenTimeoutMs)) {
        return "recovery: the book did not open";
    }
    if (!rig.applyStyle(styleMap(20, "sepia", true), kOpenTimeoutMs)) {
        return "recovery: page mode could not be set";
    }
    for (int i = 0; i < 3; ++i) {
        if (rig.timedMove(1, kStepTimeoutMs) < 0 || !rig.idle(kStepTimeoutMs)) {
            return "recovery: page step failed";
        }
    }

    // Critical low memory: glyph, image and L2 tiers go; the page on screen and reading continue.
    const int t = rig.session.current();
    rig.pool.submit(new SlotCallJob(&rig.engine, "onLowMemory", 2), core::kPrioLayoutVisible, t, 0,
                    core::kTaskKeepWhenStale);
    if (!rig.idle(kStepTimeoutMs)) {
        return "recovery: onLowMemory did not finish";
    }
    if (rig.engine.cacheUsedBytes(core::kCacheGlyph) != 0 ||
        rig.engine.cacheUsedBytes(core::kCacheImages) != 0 || rig.engine.cachedWindowCount() != 0) {
        return "recovery: critical low memory left glyph, image or L2 bytes";
    }
    if (rig.timedMove(1, kStepTimeoutMs) < 0 || !rig.idle(kStepTimeoutMs) || !rig.sink.last().damaged) {
        return "recovery: reading did not continue (or the page was not repainted) after low memory";
    }

    // Warm reopen comes from L3; then every layout file is damaged and the next open must rebuild.
    QElapsedTimer warm;
    warm.start();
    if (!rig.open(big, kOpenTimeoutMs) || !rig.idle(kOpenTimeoutMs)) {
        return "recovery: warm reopen failed";
    }
    const long long warmMs = micros(warm) / 1000;
    qint64 bytes = 0;
    const int files = disk.fileCount(big.bookId, &bytes);
    if (files < 1) {
        return "recovery: no L3 layout file was written";
    }
    if (rig.engine.diskHits() < 1) {
        return "recovery: the warm reopen did not use the L3 layout file";
    }
    const QDir dir(paths.layoutCacheDirectory(big.bookId));
    const QStringList names = dir.entryList(QStringList() << "*.blc", QDir::Files);
    for (int i = 0; i < names.size(); ++i) {
        QFile f(dir.filePath(names.at(i)));
        if (!f.open(QIODevice::ReadWrite) || f.size() < 16) {
            return "recovery: cannot damage a layout cache file";
        }
        f.seek(f.size() / 2);
        char byte = 0;
        f.read(&byte, 1);
        f.seek(f.size() / 2);
        byte = static_cast<char>(byte ^ 0xFF);
        f.write(&byte, 1);
        f.close();
    }
    const unsigned long rebuildsBefore = rig.engine.diskRebuilds();
    if (!rig.open(big, kOpenTimeoutMs) || !rig.idle(kOpenTimeoutMs)) {
        return "recovery: reopen after damage failed";
    }
    if (rig.engine.diskRebuilds() <= rebuildsBefore) {
        return "recovery: a damaged layout cache file was not detected";
    }
    if (rig.sink.last().generation != big.generation || disk.fileCount(big.bookId) < 1) {
        return "recovery: the damaged layout file was not rebuilt";
    }
    *notes << QString("recovery: low memory shrink ok, warm reopen %1 ms from L3 (%2 files), "
                      "%3 damaged file(s) detected and rebuilt")
                  .arg(warmMs).arg(files).arg(names.size());
    return QString();
}

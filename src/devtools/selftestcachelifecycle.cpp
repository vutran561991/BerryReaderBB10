#include "selftestcachelifecycle.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtGui/QImage>

#include <vector>

#include "core/cachebudget.h"
#include "core/diskquota.h"
#include "core/layoutcodec.h"
#include "core/lrucache.h"
#include "platform/imagedecoder.h"
#include "platform/importjob.h"
#include "platform/layoutdiskcache.h"
#include "platform/nativereaderengine.h"
#include "platform/sessiontoken.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestnativepreview.h"

namespace core = berryreader::core;

namespace {

const char *const kBookId = "00000000-0000-4000-8000-0000000000c1";
const char *const kGeneration = "g1";
const char *const kConfigKey = "lk1-0123456789abcdef";

QByteArray readBytes(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(bytes) == bytes.size();
}

/** A small laid-out window: two blocks, each with one line, one run and a few glyphs. */
std::vector<core::LayoutBlock> sampleWindow()
{
    std::vector<core::LayoutBlock> blocks;
    for (unsigned long b = 0; b < 2; ++b) {
        core::LayoutBlock blk;
        blk.blockId = 10 + b;
        blk.chunkId = 3;
        blk.totalHeightPx = 30;
        core::LayoutLine line;
        line.blockId = blk.blockId;
        line.heightPx = 30;
        line.widthPx = 300;
        core::LayoutRun run;
        run.pixelSize = 20;
        for (unsigned long g = 0; g < 8; ++g) {
            core::ShapedGlyph glyph;
            glyph.glyphId = 100 + g;
            glyph.cluster = g;
            glyph.xAdvance = 640;
            run.glyphs.push_back(glyph);
        }
        line.runs.push_back(run);
        blk.lines.push_back(line);
        blocks.push_back(blk);
    }
    return blocks;
}

/** L1/L2: byte-bounded LRU with pinning and the low-memory shrink targets. */
QString checkBudgetAndLru(QStringList *notes)
{
    core::CacheBudget budget;
    if (budget.totalLimit() != core::kProvisionalBudgetBytes) {
        return "budget categories do not add up to 64 MiB";
    }
    typedef core::BoundedLru<int, std::vector<unsigned char> > Cache;
    Cache cache(&budget, core::kCacheGlyph, 1000);
    const unsigned long long mib = core::kBytesPerMiB;
    for (int i = 0; i < 12; ++i) {
        const std::vector<unsigned char> chunk(static_cast<std::size_t>(mib), 1);
        cache.insert(i, chunk, mib);
        if (budget.used(core::kCacheGlyph) > budget.limit(core::kCacheGlyph)) {
            return "LRU went over its byte cap";
        }
    }
    if (cache.size() != 8 || cache.peek(0) != 0 || cache.peek(11) == 0) {
        return "LRU did not evict the oldest entries first";
    }
    cache.pin(11);
    cache.shrinkToBytes(core::shrinkTargetBytes(budget.limit(core::kCacheGlyph), core::kPressureLow));
    if (budget.used(core::kCacheGlyph) > 4 * mib || cache.peek(11) == 0) {
        return "low-memory shrink missed its 50% target or lost a pinned entry";
    }
    cache.clearUnpinned();
    if (cache.size() != 1 || cache.peek(11) == 0 || budget.used(core::kCacheGlyph) != mib) {
        return "critical shrink should leave only the pinned entry";
    }
    cache.unpin(11);
    cache.clearUnpinned();
    if (budget.used(core::kCacheGlyph) != 0) {
        return "budget not released after the last eviction";
    }
    *notes << "L1/L2 bounded LRU, pinning and shrink OK";
    return QString();
}

/** L3 disk cache: hit, corruption rebuild, quota, temp refusal, and protected paths on clear. */
QString checkDiskCache(const QString &root, QStringList *notes)
{
    const StoragePaths paths(root);
    const QString id = QString::fromLatin1(kBookId);
    const QString original = paths.originalDirectory(id) + "/book.epub";
    const QString optimized = paths.optimizedGenerationDirectory(id, kGeneration) + "/manifest.json";
    const QString cover = paths.coverFile(id);
    const QString font = paths.fontsDirectory() + "/custom-selftest/font.ttf";
    const QString database = paths.databaseFile();
    const QString protectedFiles[] = {original, optimized, cover, font, database};
    for (int i = 0; i < 5; ++i) {
        if (!writeBytes(protectedFiles[i], QByteArray("keep-me-") + QByteArray::number(i))) {
            return "cannot write protected fixture " + QString::number(i);
        }
    }

    LayoutDiskCache disk(paths);
    const core::LayoutCacheKey key(kGeneration, 3, kConfigKey);
    const std::vector<core::LayoutBlock> window = sampleWindow();
    if (!disk.store(id, key, window) || disk.fileCount(id) != 1) {
        return "store did not write exactly one file";
    }
    std::vector<core::LayoutBlock> back;
    if (disk.load(id, key, &back) != LayoutDiskCache::kHit || back.size() != window.size() ||
        back[1].lines[0].runs[0].glyphs.size() != 8) {
        return "stored window did not load back";
    }

    // Temp budget with no room: the cache reports a miss instead of reading.
    core::CacheBudget tiny;
    tiny.setLimit(core::kCacheTemp, 8);
    if (disk.load(id, key, &back, &tiny) != LayoutDiskCache::kMiss) {
        return "load ignored the temp budget";
    }

    // Corruption: one flipped byte is detected, the file is deleted, the next load misses.
    const QString file = paths.layoutCacheDirectory(id) + "/" +
        QString::fromLatin1(core::layoutCacheFileName(key).c_str());
    QByteArray bytes = readBytes(file);
    if (bytes.size() < 40) {
        return "cache file missing";
    }
    bytes[bytes.size() - 3] = static_cast<char>(bytes[bytes.size() - 3] ^ 0x5A);
    if (!writeBytes(file, bytes)) {
        return "cannot corrupt the cache file";
    }
    if (disk.load(id, key, &back) != LayoutDiskCache::kRebuilt || QFile::exists(file) ||
        disk.load(id, key, &back) != LayoutDiskCache::kMiss) {
        return "corrupt cache file was not discarded and rebuilt";
    }

    // Quota: more files than the cap keeps the folder at the cap and keeps the newest.
    const unsigned long extra = static_cast<unsigned long>(core::kLayoutCacheMaxFiles) + 6;
    for (unsigned long chunk = 100; chunk < 100 + extra; ++chunk) {
        if (!disk.store(id, core::LayoutCacheKey(kGeneration, chunk, kConfigKey), window)) {
            return "store failed while filling the quota";
        }
    }
    qint64 total = 0;
    const int files = disk.fileCount(id, &total);
    if (files > static_cast<int>(core::kLayoutCacheMaxFiles) ||
        static_cast<unsigned long long>(total) > core::kLayoutCacheQuotaBytes ||
        disk.load(id, core::LayoutCacheKey(kGeneration, 100 + extra - 1, kConfigKey), &back) !=
            LayoutDiskCache::kHit) {
        return "quota was not enforced or the newest file was evicted";
    }

    // Clear: every layout folder goes, everything else stays byte for byte.
    int books = 0;
    if (!disk.clearAll(&books) || books < 1 || QDir(paths.layoutCacheDirectory(id)).exists()) {
        return "clear layout cache left a cache folder behind";
    }
    for (int i = 0; i < 5; ++i) {
        if (readBytes(protectedFiles[i]) != QByteArray("keep-me-") + QByteArray::number(i)) {
            return "clear layout cache changed a protected file: " + QString::number(i);
        }
    }
    *notes << QString("L3 cache hit/rebuild/quota (%1 files, %2 bytes) and protected paths OK")
                  .arg(files).arg(total);
    return QString();
}

/** Bounded image decode and session cancellation. */
QString checkImageDecoder(const QString &root, QStringList *notes)
{
    int w = 0;
    int h = 0;
    if (!ImageDecoder::boundedSize(2000, 1000, 400 * 1024, &w, &h) ||
        static_cast<long long>(w) * h * 4 > 400 * 1024 || w < 1 || h < 1) {
        return "boundedSize exceeded its byte cap";
    }
    const QString small = root + "/small.png";
    const QString big = root + "/big.png";
    QImage img(64, 32, QImage::Format_ARGB32);
    img.fill(0xFF336699);
    if (!img.save(small, "PNG")) {
        return "cannot write the fixture image";
    }
    SessionToken session(1);
    QImage out;
    QString error;
    if (!ImageDecoder::decodeScaled(small, 32, 16, 1024 * 1024, &session, 1, &out, &error) ||
        out.width() != 32 || out.height() != 16) {
        return "scaled decode failed: " + error;
    }
    // A request over the byte cap is shrunk, never decoded at full size.
    if (!ImageDecoder::decodeScaled(small, 64, 32, 4 * 16 * 8, &session, 1, &out, &error) ||
        static_cast<long long>(out.width()) * out.height() * 4 > 4 * 16 * 8) {
        return "decode ignored the byte cap";
    }
    // A big PNG must decode in full, so it is refused (the page shows a placeholder).
    QImage large(2100, 2100, QImage::Format_RGB32);
    large.fill(0xFFFFFFFF);
    if (!large.save(big, "PNG") ||
        ImageDecoder::decodeScaled(big, 100, 100, 1024 * 1024, &session, 1, &out, &error) ||
        !error.contains("too large")) {
        return "oversized PNG was not refused";
    }
    // Book switch: the old ticket is stale, so the job is dropped before any decode.
    session.advance();
    if (ImageDecoder::decodeScaled(small, 32, 16, 1024 * 1024, &session, 1, &out, &error) ||
        error != "cancelled") {
        return "stale session was not cancelled";
    }
    // Garbage is refused without a crash.
    const QString junk = root + "/junk.png";
    writeBytes(junk, QByteArray(100, 'x'));
    if (ImageDecoder::decodeScaled(junk, 10, 10, 1024 * 1024, &session, 2, &out, &error)) {
        return "garbage file decoded";
    }
    *notes << "bounded image decode and stale-session cancel OK";
    return QString();
}

/** Engine: budget charges, low-memory shrink keeps the page, a stale command changes nothing. */
QString checkEngine(const QString &root, QStringList *notes)
{
    const QString fonts = QCoreApplication::applicationDirPath() + "/assets/fonts";
    SessionToken session(1);
    NativeReaderEngine engine(root, fonts, &session);
    engine.openSample(session.current());
    const unsigned long long layout = engine.cacheUsedBytes(core::kCacheLayout);
    if (layout == 0 || engine.cacheUsedBytes(core::kCacheGlyph) == 0) {
        return "opening the sample charged nothing to the layout or glyph budget";
    }
    engine.onLowMemory(1);
    if (engine.cacheUsedBytes(core::kCacheGlyph) > engine.cacheLimitBytes(core::kCacheGlyph) / 2) {
        return "low-memory warning did not shrink the glyph cache to half";
    }
    engine.onLowMemory(2);
    if (engine.cacheUsedBytes(core::kCacheGlyph) != 0 ||
        engine.cacheUsedBytes(core::kCacheImages) != 0 || engine.cachedWindowCount() != 0 ||
        engine.cacheUsedBytes(core::kCacheLayout) != layout) {
        return "critical warning must empty L2 and keep only the window on screen";
    }
    // A command queued before a book switch is dropped at entry and changes nothing.
    const int oldTicket = session.current();
    session.advance();
    engine.closeBook(session.current());
    if (engine.cacheUsedBytes(core::kCacheLayout) != 0 ||
        engine.cacheUsedBytes(core::kCacheContent) != 0) {
        return "closing the book did not release its layout and content budget";
    }
    engine.openSample(oldTicket);
    if (engine.cacheUsedBytes(core::kCacheLayout) != 0) {
        return "a stale open command changed the new session";
    }
    engine.openSample(session.current());
    if (engine.cacheUsedBytes(core::kCacheLayout) == 0) {
        return "the current session could not open the sample";
    }
    engine.shutdown();
    if (engine.cacheUsedBytes(core::kCacheLayout) != 0) {
        return "shutdown left layout bytes charged";
    }
    *notes << "engine low-memory shrink and book-switch isolation OK";
    return QString();
}

class CacheLifecycleCase : public SelfTestCase
{
public:
    QString id() const { return "cache-lifecycle"; }
    QString englishName() const { return "Cache tiers and bounded resource lifecycle"; }
    QString title() const
    {
        return QCoreApplication::translate("SelfTest", "Cache lifecycle");
    }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks L1/L2 cache limits and pinning, the layout disk cache (hit, corruption rebuild, quota), that Clear layout cache keeps books, fonts, covers and the database, bounded image decode, and low-memory and book-switch handling.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        const QString root = QDir::currentPath() + "/data/selftest-cachelifecycle";
        ImportJob::removeTree(root);
        QDir().mkpath(root);
        QStringList notes;
        QString error = checkBudgetAndLru(&notes);
        if (error.isEmpty()) {
            error = checkDiskCache(root, &notes);
        }
        if (error.isEmpty()) {
            error = checkImageDecoder(root, &notes);
        }
        if (error.isEmpty()) {
            error = checkEngine(root, &notes);
        }
        if (error.isEmpty()) {
            error = checkStylePreview(root, &notes);
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(core::kStatusFail, error);
        }
        return SelfTestOutcome(core::kStatusPass, notes.join("; "));
    }
};

} // namespace

SelfTestCase *createCacheLifecycleSelfTest()
{
    return new CacheLifecycleCase();
}

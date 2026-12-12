#ifndef BERRYREADER_CORE_CACHEBUDGET_H
#define BERRYREADER_CORE_CACHEBUDGET_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The provisional in-memory budget of the native reader, the L1 hot-page
// window and the deterministic low-memory shrink policy.
//
// The numbers below are PROVISIONAL: they are a starting design, not a measurement. They are
// recalibrated from real Passport RSS logs in the device pass; until then they are
// not measured.

#include <cstddef>

namespace berryreader {
namespace core {

/** What a cached byte is spent on. Each category has its own fixed cap. */
enum CacheCategory {
    kCacheContent = 0,  ///< Decoded BBIF block/chunk data.
    kCacheLayout,       ///< Laid-out chunk windows (L1 active window and L2 windows).
    kCacheGlyph,        ///< Rasterised glyph bitmaps.
    kCacheImages,       ///< Decoded, viewport-scaled illustrations.
    kCacheBuffers,      ///< Offscreen frame buffers.
    kCacheTemp,         ///< Short-lived work memory (for example a layout cache file being read).
    kCacheCategoryCount
};

const unsigned long long kBytesPerMiB = 1024ULL * 1024ULL;

/** Provisional total of every category: 64 MiB. */
const unsigned long long kProvisionalBudgetBytes = 64ULL * kBytesPerMiB;

/** How urgently memory must be given back (maps bb::LowMemoryWarningLevel). */
enum MemoryPressure {
    kPressureNormal = 0,
    kPressureLow = 1,      ///< Device is running low: halve every cache.
    kPressureCritical = 2  ///< Device is critically low: empty everything that is not pinned.
};

/** Radius bounds of the L1 hot window: current page plus 1..2 pages on each side. */
const int kL1MinRadius = 1;
const int kL1MaxRadius = 2;

/** Inclusive range of page indexes; `first > last` means empty. */
struct PageWindow {
    PageWindow() : first(0), last(-1) {}
    PageWindow(long f, long l) : first(f), last(l) {}

    long first;
    long last;

    bool empty() const { return first > last; }
    bool contains(long page) const { return page >= first && page <= last; }
};

/** Short English name of a category for logs ("glyph"), or "unknown". */
const char *cacheCategoryName(CacheCategory category);

/** Provisional cap of one category in bytes (content 8, layout 8, glyph 8, images 16, buffers 16, temp 8 MiB). */
unsigned long long defaultCacheLimit(CacheCategory category);

/**
 * Cap for the L1 hot window radius at this pressure: 2 when normal, 1 otherwise (never below
 * kL1MinRadius, so the page being read and its neighbours stay ready).
 */
int l1RadiusFor(MemoryPressure pressure);

/**
 * The hot pages around `currentPage`: `currentPage - radius .. currentPage + radius` clamped
 * to `0 .. pageCount - 1`. `radius` is clamped to kL1MinRadius..kL1MaxRadius. Empty when
 * `pageCount <= 0`; a `currentPage` outside the book is clamped first.
 */
PageWindow l1PageWindow(long currentPage, long pageCount, int radius);

/**
 * The cap a category shrinks to at this pressure: `limit` when normal, half of it when low,
 * zero when critical.
 */
unsigned long long shrinkTargetBytes(unsigned long long limit, MemoryPressure pressure);

/**
 * Fills `order` with every category once, in the order caches give memory back: temp first,
 * then buffers, images, glyphs, layouts and content last (content is cheapest to keep and the
 * most expensive to rebuild). The order never changes, so a low-memory run is reproducible.
 * @param order array of kCacheCategoryCount entries
 */
void shrinkOrder(CacheCategory order[kCacheCategoryCount]);

/**
 * Allocation tracker for the provisional 64 MiB budget. It does not allocate anything: caches
 * ask `tryReserve()` before they keep bytes and `release()` when they drop them. Single
 * threaded (one owner thread, like the engine that holds it).
 */
class CacheBudget
{
public:
    /** Every category at its defaultCacheLimit(). */
    CacheBudget();

    /** Sets a cap; used bytes stay as they are, so lowering a cap can leave a category over it. */
    void setLimit(CacheCategory category, unsigned long long bytes);

    unsigned long long limit(CacheCategory category) const;
    unsigned long long used(CacheCategory category) const;
    /** Highest used value since construction or resetStats(). */
    unsigned long long peak(CacheCategory category) const;
    /** Sum of every category limit. */
    unsigned long long totalLimit() const;
    /** Sum of every category's used bytes. */
    unsigned long long totalUsed() const;
    /** Bytes still free under the cap of a category (0 when at or over it). */
    unsigned long long available(CacheCategory category) const;

    /**
     * Reserves bytes for an evictable item.
     * @return false (and counts a rejection) when the category would exceed its cap, or the
     *         sum would overflow; nothing is reserved then
     */
    bool tryReserve(CacheCategory category, unsigned long long bytes);

    /**
     * Reserves bytes for an item that must exist (the active window being read). Always
     * succeeds; the overrun is counted when the category ends above its cap.
     */
    void reserveActive(CacheCategory category, unsigned long long bytes);

    /**
     * Gives bytes back.
     * @return false when more than the used amount was released (accounting bug; used is
     *         clamped to zero and the underflow is counted)
     */
    bool release(CacheCategory category, unsigned long long bytes);

    /** True when the category holds more than its cap (after reserveActive or setLimit). */
    bool overLimit(CacheCategory category) const;

    unsigned long rejections(CacheCategory category) const;
    unsigned long overruns(CacheCategory category) const;
    unsigned long underflows(CacheCategory category) const;

    /** Clears peak and the three counters; used bytes are kept. */
    void resetStats();

private:
    static std::size_t indexOf(CacheCategory category);

    unsigned long long m_limit[kCacheCategoryCount];
    unsigned long long m_used[kCacheCategoryCount];
    unsigned long long m_peak[kCacheCategoryCount];
    unsigned long m_rejections[kCacheCategoryCount];
    unsigned long m_overruns[kCacheCategoryCount];
    unsigned long m_underflows[kCacheCategoryCount];
};

} // namespace core
} // namespace berryreader

#endif

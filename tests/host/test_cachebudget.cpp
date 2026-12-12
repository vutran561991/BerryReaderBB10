#include "doctest.h"

#include <cstring>
#include <vector>

#include "core/cachebudget.h"
#include "core/lrucache.h"

using namespace berryreader::core;

TEST_CASE("cache budget categories add up to the provisional 64 MiB")
{
    CacheBudget budget;
    CHECK(budget.totalLimit() == kProvisionalBudgetBytes);
    CHECK(budget.limit(kCacheContent) == 8 * kBytesPerMiB);
    CHECK(budget.limit(kCacheLayout) == 8 * kBytesPerMiB);
    CHECK(budget.limit(kCacheGlyph) == 8 * kBytesPerMiB);
    CHECK(budget.limit(kCacheImages) == 16 * kBytesPerMiB);
    CHECK(budget.limit(kCacheBuffers) == 16 * kBytesPerMiB);
    CHECK(budget.limit(kCacheTemp) == 8 * kBytesPerMiB);
    CHECK(budget.totalUsed() == 0);
    CHECK(defaultCacheLimit(static_cast<CacheCategory>(99)) == 0);
}

TEST_CASE("cache category names are stable")
{
    CHECK(std::strcmp(cacheCategoryName(kCacheContent), "content") == 0);
    CHECK(std::strcmp(cacheCategoryName(kCacheLayout), "layout") == 0);
    CHECK(std::strcmp(cacheCategoryName(kCacheGlyph), "glyph") == 0);
    CHECK(std::strcmp(cacheCategoryName(kCacheImages), "images") == 0);
    CHECK(std::strcmp(cacheCategoryName(kCacheBuffers), "buffers") == 0);
    CHECK(std::strcmp(cacheCategoryName(kCacheTemp), "temp") == 0);
    CHECK(std::strcmp(cacheCategoryName(static_cast<CacheCategory>(42)), "unknown") == 0);
}

TEST_CASE("tryReserve refuses what does not fit and counts the rejection")
{
    CacheBudget budget;
    CHECK(budget.tryReserve(kCacheGlyph, 8 * kBytesPerMiB));
    CHECK(budget.used(kCacheGlyph) == 8 * kBytesPerMiB);
    CHECK(budget.available(kCacheGlyph) == 0);
    CHECK_FALSE(budget.tryReserve(kCacheGlyph, 1));
    CHECK(budget.rejections(kCacheGlyph) == 1);
    CHECK(budget.used(kCacheGlyph) == 8 * kBytesPerMiB);
    // Another category is not affected.
    CHECK(budget.tryReserve(kCacheImages, 1));
    // A request that would overflow the counter is refused, not wrapped.
    CHECK_FALSE(budget.tryReserve(kCacheImages, ~0ULL));
    CHECK(budget.rejections(kCacheImages) == 1);
}

TEST_CASE("release gives bytes back and flags an underflow")
{
    CacheBudget budget;
    REQUIRE(budget.tryReserve(kCacheLayout, 1000));
    CHECK(budget.release(kCacheLayout, 400));
    CHECK(budget.used(kCacheLayout) == 600);
    CHECK(budget.peak(kCacheLayout) == 1000);
    CHECK_FALSE(budget.release(kCacheLayout, 601));
    CHECK(budget.used(kCacheLayout) == 0);
    CHECK(budget.underflows(kCacheLayout) == 1);
}

TEST_CASE("reserveActive always succeeds and records an overrun")
{
    CacheBudget budget;
    budget.reserveActive(kCacheLayout, 4 * kBytesPerMiB);
    CHECK_FALSE(budget.overLimit(kCacheLayout));
    CHECK(budget.overruns(kCacheLayout) == 0);
    budget.reserveActive(kCacheLayout, 6 * kBytesPerMiB);
    CHECK(budget.overLimit(kCacheLayout));
    CHECK(budget.overruns(kCacheLayout) == 1);
    CHECK(budget.used(kCacheLayout) == 10 * kBytesPerMiB);
    CHECK(budget.available(kCacheLayout) == 0);
    CHECK_FALSE(budget.tryReserve(kCacheLayout, 1));
    // Saturates instead of wrapping.
    budget.reserveActive(kCacheLayout, ~0ULL);
    CHECK(budget.used(kCacheLayout) == ~0ULL);
}

TEST_CASE("setLimit and resetStats")
{
    CacheBudget budget;
    budget.reserveActive(kCacheTemp, 100);
    CHECK_FALSE(budget.tryReserve(kCacheTemp, 8 * kBytesPerMiB));
    budget.setLimit(kCacheTemp, 50);
    CHECK(budget.overLimit(kCacheTemp));
    CHECK(budget.limit(kCacheTemp) == 50);
    budget.resetStats();
    CHECK(budget.rejections(kCacheTemp) == 0);
    CHECK(budget.peak(kCacheTemp) == 100);
    CHECK(budget.used(kCacheTemp) == 100);
}

TEST_CASE("an out-of-range category falls back to temp instead of reading past the arrays")
{
    CacheBudget budget;
    CHECK(budget.tryReserve(static_cast<CacheCategory>(77), 5));
    CHECK(budget.used(kCacheTemp) == 5);
}

TEST_CASE("shrink order is fixed and covers every category once")
{
    CacheCategory order[kCacheCategoryCount];
    shrinkOrder(order);
    CHECK(order[0] == kCacheTemp);
    CHECK(order[kCacheCategoryCount - 1] == kCacheContent);
    int seen[kCacheCategoryCount] = {0, 0, 0, 0, 0, 0};
    for (int i = 0; i < kCacheCategoryCount; ++i) {
        ++seen[order[i]];
    }
    for (int i = 0; i < kCacheCategoryCount; ++i) {
        CHECK(seen[i] == 1);
    }
}

TEST_CASE("shrink targets follow the memory pressure")
{
    CHECK(shrinkTargetBytes(1000, kPressureNormal) == 1000);
    CHECK(shrinkTargetBytes(1000, kPressureLow) == 500);
    CHECK(shrinkTargetBytes(1000, kPressureCritical) == 0);
    CHECK(l1RadiusFor(kPressureNormal) == kL1MaxRadius);
    CHECK(l1RadiusFor(kPressureLow) == kL1MinRadius);
    CHECK(l1RadiusFor(kPressureCritical) == kL1MinRadius);
}

TEST_CASE("L1 page window is the current page with 1 or 2 neighbours per side")
{
    PageWindow w = l1PageWindow(10, 100, 2);
    CHECK(w.first == 8);
    CHECK(w.last == 12);
    CHECK(w.contains(10));
    CHECK_FALSE(w.contains(13));

    w = l1PageWindow(10, 100, 1);
    CHECK(w.first == 9);
    CHECK(w.last == 11);

    // The radius is clamped to 1..2.
    CHECK(l1PageWindow(10, 100, 0).first == 9);
    CHECK(l1PageWindow(10, 100, 9).first == 8);

    // Edges of the book.
    w = l1PageWindow(0, 100, 2);
    CHECK(w.first == 0);
    CHECK(w.last == 2);
    w = l1PageWindow(99, 100, 2);
    CHECK(w.first == 97);
    CHECK(w.last == 99);
    // A current page outside the book is clamped first.
    CHECK(l1PageWindow(-5, 100, 1).first == 0);
    CHECK(l1PageWindow(500, 100, 1).last == 99);
    // A one-page book and an empty book.
    w = l1PageWindow(0, 1, 2);
    CHECK(w.first == 0);
    CHECK(w.last == 0);
    CHECK(l1PageWindow(0, 0, 2).empty());
    CHECK_FALSE(PageWindow().contains(0));
}

namespace {
typedef BoundedLru<int, int> IntCache;
}

TEST_CASE("LRU cache stores, finds and counts hits")
{
    CacheBudget budget;
    IntCache cache(&budget, kCacheGlyph, 4);
    CHECK(cache.find(1) == 0);
    CHECK(cache.misses() == 1);
    int *stored = cache.insert(1, 11, 100);
    REQUIRE(stored != 0);
    CHECK(*stored == 11);
    CHECK(cache.size() == 1);
    CHECK(cache.bytes() == 100);
    CHECK(budget.used(kCacheGlyph) == 100);
    int *found = cache.find(1);
    REQUIRE(found != 0);
    CHECK(*found == 11);
    CHECK(cache.hits() == 1);
    REQUIRE(cache.peek(1) != 0);
    CHECK(cache.peek(2) == 0);
    CHECK(cache.hits() == 1);
}

TEST_CASE("LRU cache evicts the least recently used entry when full")
{
    CacheBudget budget;
    IntCache cache(&budget, kCacheGlyph, 3);
    cache.insert(1, 1, 10);
    cache.insert(2, 2, 10);
    cache.insert(3, 3, 10);
    cache.find(1);  // 2 is now the oldest
    cache.insert(4, 4, 10);
    CHECK(cache.size() == 3);
    CHECK(cache.peek(2) == 0);
    CHECK(cache.peek(1) != 0);
    CHECK(cache.peek(3) != 0);
    CHECK(cache.peek(4) != 0);
    CHECK(cache.evictions() == 1);
    CHECK(budget.used(kCacheGlyph) == 30);
}

TEST_CASE("LRU cache evicts by bytes when the budget refuses")
{
    CacheBudget budget;
    budget.setLimit(kCacheImages, 100);
    IntCache cache(&budget, kCacheImages, 50);
    cache.insert(1, 1, 60);
    cache.insert(2, 2, 30);
    // 60 + 30 + 50 > 100: evicts 1 (oldest) and then fits.
    REQUIRE(cache.insert(3, 3, 50) != 0);
    CHECK(cache.peek(1) == 0);
    CHECK(cache.peek(2) != 0);
    CHECK(cache.bytes() == 80);
    // Bigger than the whole cap: nothing is kept, the old entries are evicted trying.
    CHECK(cache.insert(4, 4, 500) == 0);
    CHECK(cache.peek(4) == 0);
    CHECK(budget.used(kCacheImages) == cache.bytes());
}

TEST_CASE("LRU cache never evicts pinned entries and shares pin counts")
{
    CacheBudget budget;
    IntCache cache(&budget, kCacheGlyph, 2);
    cache.insert(1, 1, 10);
    cache.insert(2, 2, 10);
    CHECK(cache.pin(1));
    CHECK(cache.pin(1));
    CHECK(cache.pinCount(1) == 2);
    CHECK_FALSE(cache.pin(99));
    // Entry 1 is the oldest but pinned: 2 goes.
    REQUIRE(cache.insert(3, 3, 10) != 0);
    CHECK(cache.peek(1) != 0);
    CHECK(cache.peek(2) == 0);
    // Pinning both leaves nothing to evict: the insert fails and nothing changes.
    CHECK(cache.pin(3));
    CHECK(cache.insert(4, 4, 10) == 0);
    CHECK(cache.size() == 2);
    // A pinned entry cannot be erased or replaced.
    CHECK_FALSE(cache.erase(1));
    CHECK(cache.insert(1, 100, 10) == 0);
    CHECK(*cache.peek(1) == 1);
    // One unpin of two keeps it pinned.
    CHECK(cache.unpin(1));
    CHECK(cache.pinCount(1) == 1);
    CHECK(cache.unpin(1));
    CHECK_FALSE(cache.unpin(1));
    CHECK_FALSE(cache.unpin(99));
    CHECK(cache.erase(1));
    CHECK(cache.pinCount(1) == 0);
}

TEST_CASE("LRU cache replaces an unpinned entry with the same key")
{
    CacheBudget budget;
    IntCache cache(&budget, kCacheGlyph, 4);
    cache.insert(1, 1, 10);
    REQUIRE(cache.insert(1, 2, 30) != 0);
    CHECK(cache.size() == 1);
    CHECK(*cache.peek(1) == 2);
    CHECK(cache.bytes() == 30);
    CHECK(budget.used(kCacheGlyph) == 30);
    CHECK_FALSE(cache.erase(7));
}

TEST_CASE("LRU cache shrinks to a byte target and clears unpinned entries")
{
    CacheBudget budget;
    IntCache cache(&budget, kCacheLayout, 10);
    for (int i = 0; i < 5; ++i) {
        cache.insert(i, i, 100);
    }
    cache.pin(0);
    CHECK(cache.shrinkToBytes(250) == 3);
    CHECK(cache.bytes() == 200);
    CHECK(cache.peek(0) != 0);
    CHECK(cache.peek(4) != 0);
    CHECK(cache.clearUnpinned() == 1);
    CHECK(cache.size() == 1);
    CHECK(cache.bytes() == 100);
    // Pinned bytes can stay above a target.
    CHECK(cache.shrinkToBytes(0) == 0);
    CHECK(budget.used(kCacheLayout) == 100);
}

TEST_CASE("LRU cache with no entries allowed keeps nothing, and the budget is released on destruction")
{
    CacheBudget budget;
    {
        IntCache none(&budget, kCacheGlyph, 0);
        CHECK(none.insert(1, 1, 10) == 0);
        CHECK(none.maxEntries() == 0);
        IntCache some(&budget, kCacheGlyph, 2);
        some.insert(1, 1, 64);
        CHECK(budget.used(kCacheGlyph) == 64);
    }
    CHECK(budget.used(kCacheGlyph) == 0);
}

TEST_CASE("LRU cache insertSwap moves a big value without copying it")
{
    CacheBudget budget;
    BoundedLru<int, std::vector<int> > cache(&budget, kCacheLayout, 2);
    std::vector<int> big(1000, 7);
    std::vector<int> *slot = cache.insertSwap(1, big, 4000);
    REQUIRE(slot != 0);
    CHECK(slot->size() == 1000);
    CHECK(big.empty());
    std::vector<int> other(5, 1);
    cache.pin(1);
    CHECK(cache.insertSwap(1, other, 20) == 0);
    CHECK(other.size() == 5);
}

#include "cachebudget.h"

namespace berryreader {
namespace core {

namespace {

const unsigned long long kMaxBytes = ~0ULL;
const std::size_t kCategories = static_cast<std::size_t>(kCacheCategoryCount);

} // namespace

const char *cacheCategoryName(CacheCategory category)
{
    switch (category) {
    case kCacheContent: return "content";
    case kCacheLayout: return "layout";
    case kCacheGlyph: return "glyph";
    case kCacheImages: return "images";
    case kCacheBuffers: return "buffers";
    case kCacheTemp: return "temp";
    default: return "unknown";
    }
}

unsigned long long defaultCacheLimit(CacheCategory category)
{
    switch (category) {
    case kCacheContent: return 8ULL * kBytesPerMiB;
    case kCacheLayout: return 8ULL * kBytesPerMiB;
    case kCacheGlyph: return 8ULL * kBytesPerMiB;
    case kCacheImages: return 16ULL * kBytesPerMiB;
    case kCacheBuffers: return 16ULL * kBytesPerMiB;
    case kCacheTemp: return 8ULL * kBytesPerMiB;
    default: return 0;
    }
}

int l1RadiusFor(MemoryPressure pressure)
{
    return pressure == kPressureNormal ? kL1MaxRadius : kL1MinRadius;
}

PageWindow l1PageWindow(long currentPage, long pageCount, int radius)
{
    if (pageCount <= 0) {
        return PageWindow();
    }
    if (radius < kL1MinRadius) {
        radius = kL1MinRadius;
    } else if (radius > kL1MaxRadius) {
        radius = kL1MaxRadius;
    }
    if (currentPage < 0) {
        currentPage = 0;
    } else if (currentPage >= pageCount) {
        currentPage = pageCount - 1;
    }
    long first = currentPage - radius;
    long last = currentPage + radius;
    if (first < 0) {
        first = 0;
    }
    if (last >= pageCount) {
        last = pageCount - 1;
    }
    return PageWindow(first, last);
}

unsigned long long shrinkTargetBytes(unsigned long long limit, MemoryPressure pressure)
{
    if (pressure == kPressureCritical) {
        return 0;
    }
    return pressure == kPressureLow ? limit / 2 : limit;
}

void shrinkOrder(CacheCategory order[kCacheCategoryCount])
{
    order[0] = kCacheTemp;
    order[1] = kCacheBuffers;
    order[2] = kCacheImages;
    order[3] = kCacheGlyph;
    order[4] = kCacheLayout;
    order[5] = kCacheContent;
}

CacheBudget::CacheBudget()
{
    for (std::size_t i = 0; i < kCategories; ++i) {
        m_limit[i] = defaultCacheLimit(static_cast<CacheCategory>(i));
        m_used[i] = 0;
        m_peak[i] = 0;
        m_rejections[i] = 0;
        m_overruns[i] = 0;
        m_underflows[i] = 0;
    }
}

std::size_t CacheBudget::indexOf(CacheCategory category)
{
    return (category >= 0 && static_cast<std::size_t>(category) < kCategories) ? static_cast<std::size_t>(category)
                                                              : static_cast<std::size_t>(kCacheTemp);
}

void CacheBudget::setLimit(CacheCategory category, unsigned long long bytes)
{
    m_limit[indexOf(category)] = bytes;
}

unsigned long long CacheBudget::limit(CacheCategory category) const
{
    return m_limit[indexOf(category)];
}

unsigned long long CacheBudget::used(CacheCategory category) const
{
    return m_used[indexOf(category)];
}

unsigned long long CacheBudget::peak(CacheCategory category) const
{
    return m_peak[indexOf(category)];
}

unsigned long long CacheBudget::totalLimit() const
{
    unsigned long long sum = 0;
    for (std::size_t i = 0; i < kCategories; ++i) {
        sum += m_limit[i];
    }
    return sum;
}

unsigned long long CacheBudget::totalUsed() const
{
    unsigned long long sum = 0;
    for (std::size_t i = 0; i < kCategories; ++i) {
        sum += m_used[i];
    }
    return sum;
}

unsigned long long CacheBudget::available(CacheCategory category) const
{
    const std::size_t i = indexOf(category);
    return m_used[i] >= m_limit[i] ? 0ULL : m_limit[i] - m_used[i];
}

bool CacheBudget::tryReserve(CacheCategory category, unsigned long long bytes)
{
    const std::size_t i = indexOf(category);
    if (bytes > kMaxBytes - m_used[i] || m_used[i] + bytes > m_limit[i]) {
        ++m_rejections[i];
        return false;
    }
    m_used[i] += bytes;
    if (m_used[i] > m_peak[i]) {
        m_peak[i] = m_used[i];
    }
    return true;
}

void CacheBudget::reserveActive(CacheCategory category, unsigned long long bytes)
{
    const std::size_t i = indexOf(category);
    // Saturate instead of wrapping: an absurd request must not make the tracker forget usage.
    m_used[i] = bytes > kMaxBytes - m_used[i] ? kMaxBytes : m_used[i] + bytes;
    if (m_used[i] > m_peak[i]) {
        m_peak[i] = m_used[i];
    }
    if (m_used[i] > m_limit[i]) {
        ++m_overruns[i];
    }
}

bool CacheBudget::release(CacheCategory category, unsigned long long bytes)
{
    const std::size_t i = indexOf(category);
    if (bytes > m_used[i]) {
        m_used[i] = 0;
        ++m_underflows[i];
        return false;
    }
    m_used[i] -= bytes;
    return true;
}

bool CacheBudget::overLimit(CacheCategory category) const
{
    const std::size_t i = indexOf(category);
    return m_used[i] > m_limit[i];
}

unsigned long CacheBudget::rejections(CacheCategory category) const
{
    return m_rejections[indexOf(category)];
}

unsigned long CacheBudget::overruns(CacheCategory category) const
{
    return m_overruns[indexOf(category)];
}

unsigned long CacheBudget::underflows(CacheCategory category) const
{
    return m_underflows[indexOf(category)];
}

void CacheBudget::resetStats()
{
    for (std::size_t i = 0; i < kCategories; ++i) {
        m_peak[i] = m_used[i];
        m_rejections[i] = 0;
        m_overruns[i] = 0;
        m_underflows[i] = 0;
    }
}

} // namespace core
} // namespace berryreader

// Cache tiers, session lifecycle and low-memory handling of NativeReaderEngine (split
// from nativereaderengine.cpp to keep each translation unit small).
#include "nativereaderengine.h"

#include <QtCore/QDebug>

#include <sstream>

#include "sessiontoken.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/** Estimated heap bytes of decoded raw blocks (struct size, text, runs and anchors). */
unsigned long long estimateRawBytes(const std::vector<core::BbifBlockData> &blocks)
{
    unsigned long long total = 0;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        total += sizeof(core::BbifBlockData) + blocks[i].text.size() +
                 blocks[i].inlineRuns.size() * sizeof(core::BbifInlineRun) +
                 blocks[i].anchors.size() * sizeof(core::BbifBlockAnchor);
    }
    return total;
}

} // namespace

unsigned long long NativeReaderEngine::windowBytes(const WindowState &state)
{
    return core::estimateLayoutBytes(state.layoutBlocks) + estimateRawBytes(state.rawBlocks);
}

bool NativeReaderEngine::beginJob(int token)
{
    m_activeToken = token;
    // A ticket change (chapter switch, new book) must rebind the store's per-read check.
    m_store.bindSession(m_session, token);
    return !isStale();
}

bool NativeReaderEngine::isStale() const
{
    return m_session != 0 && !m_session->isCurrent(m_activeToken);
}

unsigned long long NativeReaderEngine::cacheUsedBytes(core::CacheCategory category) const
{
    return m_budget.used(category);
}

unsigned long long NativeReaderEngine::cacheLimitBytes(core::CacheCategory category) const
{
    return m_budget.limit(category);
}

bool NativeReaderEngine::ImageCacheKey::operator<(const ImageCacheKey &other) const
{
    if (resourceId != other.resourceId) return resourceId < other.resourceId;
    if (width != other.width) return width < other.width;
    return height < other.height;
}

std::string NativeReaderEngine::windowId(int spineIndex, unsigned long centerChunk) const
{
    std::ostringstream id;
    id << utf8(m_bookId) << '|' << utf8(m_generation) << '|' << spineIndex << '|' << centerChunk;
    return id.str();
}

void NativeReaderEngine::releaseActiveBytes()
{
    m_budget.release(core::kCacheLayout, m_activeLayoutBytes);
    m_budget.release(core::kCacheContent, m_activeContentBytes);
    m_activeLayoutBytes = 0;
    m_activeContentBytes = 0;
}

void NativeReaderEngine::reserveActiveBytes()
{
    releaseActiveBytes();
    m_activeLayoutBytes = core::estimateLayoutBytes(m_layoutBlocks);
    m_activeContentBytes = estimateRawBytes(m_rawBlocks);
    // The window being read must exist, so it is charged even above the cap; L2 then gives
    // way, which keeps the layout category at (active window) + (whatever still fits).
    m_budget.reserveActive(core::kCacheLayout, m_activeLayoutBytes);
    m_budget.reserveActive(core::kCacheContent, m_activeContentBytes);
    if (m_budget.overLimit(core::kCacheLayout)) {
        const unsigned long long excess = m_budget.used(core::kCacheLayout) -
                                          m_budget.limit(core::kCacheLayout);
        const unsigned long long held = m_windowCache.bytes();
        m_windowCache.shrinkToBytes(held > excess ? held - excess : 0ULL);
    }
}

void NativeReaderEngine::dropWindowState()
{
    releaseActiveBytes();
    invalidatePreloads();
    m_lastShownKey.clear();
    // swap with empty vectors: clear() would keep the capacity of a multi-megabyte window.
    std::vector<core::BbifBlockData>().swap(m_rawBlocks);
    std::vector<unsigned long>().swap(m_rawChunkIds);
    std::vector<unsigned long>().swap(m_rawCumCodepoints);
    std::vector<core::LayoutBlock>().swap(m_layoutBlocks);
    std::vector<core::PageSlice>().swap(m_pages);
    m_scrollStartIdx = 0;
    m_scrollEndIdx = 0;
    m_currentPage = 0;
    m_windowCache.clearUnpinned();
    m_activeWindowId.clear();
    m_pendingStoreKey.clear();
    m_lastLayoutKey.clear();
    m_hasContent = false;
}

void NativeReaderEngine::retireActiveWindow()
{
    m_pendingStoreKey.clear();
    if (!m_hasContent || m_activeWindowId.empty() || m_layoutBlocks.empty() || m_rawBlocks.empty()) {
        return;
    }
    WindowState state;
    state.rawBlocks.swap(m_rawBlocks);
    state.rawChunkIds.swap(m_rawChunkIds);
    state.rawCumCodepoints.swap(m_rawCumCodepoints);
    state.layoutBlocks.swap(m_layoutBlocks);
    state.layoutKey = m_lastLayoutKey;
    state.firstChunk = m_windowFirstChunk;
    state.lastChunk = m_windowLastChunk;
    state.centerChunk = m_windowCenterChunk;
    const unsigned long long bytes = windowBytes(state);
    const std::string id = m_activeWindowId;
    m_activeWindowId.clear();
    releaseActiveBytes();
    // The budget may refuse (a window bigger than the layout cap): then it is simply dropped.
    m_windowCache.insertSwap(id, state, bytes);
}

bool NativeReaderEngine::restoreWindow(const std::string &id, const std::string &layoutKey)
{
    WindowState *state = m_windowCache.find(id);
    if (!state) {
        return false;
    }
    if (state->layoutKey != layoutKey) {
        // Laid out for another font, size or viewport: useless now.
        m_windowCache.erase(id);
        return false;
    }
    m_rawBlocks.swap(state->rawBlocks);
    m_rawChunkIds.swap(state->rawChunkIds);
    m_rawCumCodepoints.swap(state->rawCumCodepoints);
    m_layoutBlocks.swap(state->layoutBlocks);
    m_windowFirstChunk = state->firstChunk;
    m_windowLastChunk = state->lastChunk;
    m_windowCenterChunk = state->centerChunk;
    m_windowCache.erase(id);
    m_activeWindowId = id;
    m_lastLayoutKey = layoutKey;
    m_hasContent = true;
    reserveActiveBytes();
    return true;
}

bool NativeReaderEngine::loadLayoutFromDisk(const std::string &layoutKey)
{
    if (m_activeWindowId.empty()) {
        return false;
    }
    std::vector<core::LayoutBlock> blocks;
    if (!loadLayoutFromDiskFor(m_windowCenterChunk, m_rawBlocks, layoutKey, &blocks)) {
        return false;
    }
    m_layoutBlocks.swap(blocks);
    return true;
}

bool NativeReaderEngine::loadLayoutFromDiskFor(unsigned long centerChunk,
                                               const std::vector<core::BbifBlockData> &raw,
                                               const std::string &layoutKey,
                                               std::vector<core::LayoutBlock> *out)
{
    if (m_bookId.isEmpty()) {
        return false;
    }
    const core::LayoutCacheKey key(utf8(m_generation), centerChunk, layoutKey);
    std::vector<core::LayoutBlock> blocks;
    const LayoutDiskCache::LoadStatus status = m_layoutDisk.load(m_bookId, key, &blocks, &m_budget);
    if (status == LayoutDiskCache::kRebuilt) {
        ++m_diskRebuilds;
        return false;
    }
    if (status != LayoutDiskCache::kHit) {
        return false;
    }
    // The file must describe exactly the blocks in memory; anything else is damage in disguise.
    bool same = blocks.size() == raw.size();
    for (std::size_t i = 0; same && i < blocks.size(); ++i) {
        same = blocks[i].blockId == raw[i].blockId;
    }
    if (!same) {
        m_layoutDisk.erase(m_bookId, key);
        ++m_diskRebuilds;
        return false;
    }
    out->swap(blocks);
    ++m_diskHits;
    return true;
}

void NativeReaderEngine::storeLayoutToDisk(const std::string &layoutKey)
{
    if (m_activeWindowId.empty() || m_bookId.isEmpty() || m_layoutBlocks.empty() ||
        layoutKey != m_lastLayoutKey) {
        return;
    }
    const core::LayoutCacheKey key(utf8(m_generation), m_windowCenterChunk, layoutKey);
    m_layoutDisk.store(m_bookId, key, m_layoutBlocks);
}

void NativeReaderEngine::onLowMemory(int pressure)
{
    if (pressure != 1 && pressure != 2) {
        return;
    }
    const core::MemoryPressure level = pressure == 2 ? core::kPressureCritical : core::kPressureLow;
    const unsigned long long before = m_budget.totalUsed();
    // Speculative work first: a queued L3 write is not needed to keep reading.
    m_pendingStoreKey.clear();
    if (pressure == 2) {
        // The viewport drops the pixels it holds at critical pressure: the next frame must be
        // painted and sent even if the page is unchanged (render-on-demand would skip it).
        m_lastShownKey.clear();
    }

    core::CacheCategory order[core::kCacheCategoryCount];
    core::shrinkOrder(order);
    for (int i = 0; i < core::kCacheCategoryCount; ++i) {
        const unsigned long long target = core::shrinkTargetBytes(m_budget.limit(order[i]), level);
        switch (order[i]) {
        case core::kCacheImages:
            m_imageCache.shrinkToBytes(target);
            break;
        case core::kCacheGlyph:
            m_glyphCache.shrinkToBytes(target);
            break;
        case core::kCacheLayout:
            // The active window is not evictable; only L2 shrinks around it.
            m_windowCache.shrinkToBytes(target > m_activeLayoutBytes ? target - m_activeLayoutBytes : 0ULL);
            break;
        case core::kCacheBuffers:
            // Only speculative frames live here; the page on screen is held by the viewport.
            // They are cheap to paint again, so every pressure level gives them all back.
            invalidatePreloads();
            break;
        default:
            // Temp holds only transient reads and content is the active raw blocks: nothing
            // evictable here.
            break;
        }
    }
    const unsigned long long after = m_budget.totalUsed();
    const qulonglong freed = static_cast<qulonglong>(before > after ? before - after : 0ULL);
    qDebug() << "[native] low memory" << pressure << "freed bytes" << freed;
    emit memoryTrimmed(pressure, freed);
}

void NativeReaderEngine::clearLayoutCache()
{
    int books = 0;
    const bool ok = m_layoutDisk.clearAll(&books);
    m_pendingStoreKey.clear();
    emit layoutCacheCleared(ok, books);
}

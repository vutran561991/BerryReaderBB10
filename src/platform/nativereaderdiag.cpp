// Diagnostic figures of NativeReaderEngine (worker thread). They travel to the
// UI thread inside the meta map of every frame, where NativeReaderViewport hands them to PerfProbe.
// Only numbers: no chapter text, titles, snippets or file names are added here.
#include "nativereaderengine.h"

#include "nativeworkerpool.h"

namespace core = berryreader::core;

void NativeReaderEngine::addDiagMeta(QVariantMap *meta, qint64 renderMs)
{
    meta->insert("diagRenderMs", renderMs);
    // Layout time is reported once, with the first frame after the window was laid out.
    meta->insert("diagLayoutMs", m_lastLayoutMs);
    m_lastLayoutMs = -1;
    meta->insert("diagCacheContent", static_cast<qulonglong>(cacheUsedBytes(core::kCacheContent)));
    meta->insert("diagCacheLayout", static_cast<qulonglong>(cacheUsedBytes(core::kCacheLayout)));
    meta->insert("diagCacheGlyph", static_cast<qulonglong>(cacheUsedBytes(core::kCacheGlyph)));
    meta->insert("diagCacheImages", static_cast<qulonglong>(cacheUsedBytes(core::kCacheImages)));
    meta->insert("diagCacheBuffers", static_cast<qulonglong>(cacheUsedBytes(core::kCacheBuffers)));
    meta->insert("diagWindowHits", static_cast<qulonglong>(m_windowHits));
    meta->insert("diagDiskHits", static_cast<qulonglong>(m_diskHits));
    meta->insert("diagDiskRebuilds", static_cast<qulonglong>(m_diskRebuilds));
    meta->insert("diagFramesPainted", static_cast<qulonglong>(m_framesPainted));
    meta->insert("diagPreloadFramesUsed", static_cast<qulonglong>(m_preloadFramesUsed));
    meta->insert("diagCachedWindows", static_cast<qulonglong>(m_windowCache.size()));
    const unsigned long chunks = m_windowLastChunk >= m_windowFirstChunk
        ? m_windowLastChunk - m_windowFirstChunk + 1 : 0;
    meta->insert("diagActiveChunks", static_cast<qulonglong>(chunks));
    meta->insert("diagQueueDepth", m_pool ? m_pool->queueDepth() : 0);
}

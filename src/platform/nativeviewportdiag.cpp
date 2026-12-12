// Diagnostics of NativeReaderViewport (UI thread): turns the figures that
// ride on every frame into PerfProbe series, counters and gauges. Numbers only; the chapter name,
// snippet and text of the meta map are deliberately never read here.
#include "nativereaderviewport.h"

#include "perfprobe.h"

void NativeReaderViewport::recordFrameDiagnostics(const QVariantMap &meta, bool presented,
                                                  qint64 presentMs, qint64 inputToVisibleMs)
{
    if (!m_perfProbe) {
        return;
    }
    PerfProbe *p = m_perfProbe;
    if (meta.value("isOpenReady").toBool()) {
        p->setNativeContext(m_surfaceBackend, meta.value("generation").toString(), m_token);
        p->recordMemory("native.book.open");
        // Gauge names get the "native." prefix at export; the memory record above is not a gauge.
        p->recordNativeCpu("book.open");
    }
    const qint64 renderMs = meta.value("diagRenderMs", -1).toLongLong();
    if (renderMs >= 0) {
        p->recordNativeSample("render_ms", renderMs);
    }
    const qint64 layoutMs = meta.value("diagLayoutMs", -1).toLongLong();
    if (layoutMs >= 0) {
        p->recordNativeSample("layout_ms", layoutMs);
    }
    if (presented) {
        p->recordNativeSample("present_ms", presentMs);
        p->addNativeCount("frames_presented", 1);
    } else if (!meta.value("damaged", true).toBool()) {
        p->addNativeCount("frames_unchanged", 1);
    }
    // From the moment the input was received (queue wait included) until the frame that answers
    // exactly that input is on the display.
    if (inputToVisibleMs >= 0) {
        p->recordNativeSample("input_to_visible_ms", inputToVisibleMs);
    }
    p->setNativeGauge("cache.content_bytes", meta.value("diagCacheContent").toLongLong());
    p->setNativeGauge("cache.layout_bytes", meta.value("diagCacheLayout").toLongLong());
    p->setNativeGauge("cache.glyph_bytes", meta.value("diagCacheGlyph").toLongLong());
    p->setNativeGauge("cache.images_bytes", meta.value("diagCacheImages").toLongLong());
    p->setNativeGauge("cache.buffers_bytes", meta.value("diagCacheBuffers").toLongLong());
    p->setNativeGauge("cache.l2_hits", meta.value("diagWindowHits").toLongLong());
    p->setNativeGauge("cache.l3_hits", meta.value("diagDiskHits").toLongLong());
    p->setNativeGauge("cache.l3_rebuilds", meta.value("diagDiskRebuilds").toLongLong());
    p->setNativeGauge("cache.l2_windows", meta.value("diagCachedWindows").toLongLong());
    p->setNativeGauge("frames_painted", meta.value("diagFramesPainted").toLongLong());
    p->setNativeGauge("preload_frames_used", meta.value("diagPreloadFramesUsed").toLongLong());
    p->setNativeGauge("active_chunks", meta.value("diagActiveChunks").toLongLong());
    p->setNativeGauge("queue_depth", meta.value("diagQueueDepth").toLongLong());
    // Logical position as numbers (block id and code-point offset), never the text.
    p->setNativeGauge("anchor.block_id", meta.value("blockId").toLongLong());
    p->setNativeGauge("anchor.codepoint_offset", meta.value("codepointOffset").toLongLong());
}

// Low-memory and layout-cache handling of NativeReaderViewport (split from
// nativereaderviewport.cpp to keep each translation unit under ~400 lines).
#include "nativereaderviewport.h"

#include <QtCore/QDebug>

#include "governorcontrol.h"
#include "nativereaderengine.h"
#ifdef BR_DEVTOOLS
#include "perfprobe.h"
#endif

namespace core = berryreader::core;

void NativeReaderViewport::clearLayoutCache()
{
    // The engine's thread runs the worker pool, which has no event loop: commands go through it.
    submitCommand("clearLayoutCache", core::kPrioLayoutVisible, QVariant(), QVariant(), QVariant(), 0,
                  core::kTaskKeepWhenStale);
}

void NativeReaderViewport::onLowMemory(bb::LowMemoryWarningLevel::Type level)
{
    if (level != bb::LowMemoryWarningLevel::LowPriority &&
        level != bb::LowMemoryWarningLevel::HighPriority) {
        // Clear: the device recovered; the processing queue's governor may go on.
        GovernorControl::instance().setLowMemory(false);
        return;
    }
    GovernorControl::instance().setLowMemory(true);   // the queue pauses while memory is short
    const int pressure = (level == bb::LowMemoryWarningLevel::HighPriority) ? 2 : 1;
    qWarning() << "[native] low memory warning, level" << pressure;
    // First save the reading position (ReadingSession::flush), before anything can go wrong.
    emit lowMemory();
#ifdef BR_DEVTOOLS
    if (m_perfProbe) {
        m_perfProbe->addNativeCount("low_memory_events", 1);
        m_perfProbe->recordMemory("native.low_memory.before");
    }
#endif
    if (pressure == 2) {
        releaseShownFrame();
    }
    // Visible priority: it cancels queued preloads at once, and it must run even if the book
    // is switched meanwhile (the memory is short either way).
    submitCommand("onLowMemory", core::kPrioLayoutVisible, pressure, QVariant(), QVariant(), 0,
                  core::kTaskKeepWhenStale);
}

void NativeReaderViewport::releaseShownFrame()
{
    // A page that is not on the display yet keeps its pixels: they are all that can show it.
    if (!core::canReleaseFrame(m_visibility)) {
        return;
    }
    m_lastPixels = QByteArray();
    m_cpuSurface.releaseBuffers();
    m_frameHolder.released(&m_cpuSurface);
}

void NativeReaderViewport::onMemoryTrimmed(int pressure, qulonglong freedBytes)
{
    qDebug() << "[native] caches trimmed, pressure" << pressure << "freed bytes" << freedBytes;
#ifdef BR_DEVTOOLS
    if (m_perfProbe) {
        m_perfProbe->recordMemory("native.low_memory.after");
    }
#endif
}

void NativeReaderViewport::onLayoutCacheCleared(bool ok, int books)
{
    qDebug() << "[native] layout cache cleared, ok" << ok << "books" << books;
    emit layoutCacheCleared(ok, books);
}

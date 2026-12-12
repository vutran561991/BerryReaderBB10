// Speculative preloading and render-on-demand bookkeeping of NativeReaderEngine (split
// from nativereaderengine.cpp to keep each translation unit small).
//
// What is prepared ahead: the frame of the next/previous page (charged to the `buffers` cache),
// the next/previous chunk window and the start of the next chapter (laid out into L2 and L3).
// Every preload yields to visible work: it checks NativeWorkerPool::visiblePending() before it
// starts and at each index page, chunk read and layout block, and drops its result when the
// session ended or the layout changed meanwhile.
#include "nativereaderengine.h"

#include <algorithm>
#include <sstream>

#include "core/bbifformat.h"
#include "nativeworkerpool.h"
#include "sessiontoken.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

bool NativeReaderEngine::shouldYield() const
{
    return isStale() || (m_pool != 0 && m_pool->visiblePending());
}

bool NativeReaderEngine::yieldThunk(void *context)
{
    return static_cast<const NativeReaderEngine *>(context)->shouldYield();
}

void NativeReaderEngine::invalidatePreloads()
{
    // The epoch makes a frame painted for another layout, theme or window unusable even if
    // it is somehow still referenced.
    ++m_frameEpoch;
    if (m_preFrameBytes != 0) {
        m_budget.release(core::kCacheBuffers, m_preFrameBytes);
    }
    m_preFrameBytes = 0;
    std::vector<PreFrame>().swap(m_preFrames);
}

void NativeReaderEngine::trimPreFrames(int keepFirst, int keepLast)
{
    std::size_t out = 0;
    for (std::size_t i = 0; i < m_preFrames.size(); ++i) {
        PreFrame &f = m_preFrames[i];
        if (f.epoch == m_frameEpoch && f.page >= keepFirst && f.page <= keepLast) {
            if (out != i) {
                f.pixels.swap(m_preFrames[out].pixels);
                m_preFrames[out].page = f.page;
                m_preFrames[out].epoch = f.epoch;
                m_preFrames[out].bytes = f.bytes;
            }
            ++out;
        } else {
            m_budget.release(core::kCacheBuffers, f.bytes);
            m_preFrameBytes -= f.bytes;
        }
    }
    m_preFrames.resize(out);
}

bool NativeReaderEngine::takePreFrame(int page, QByteArray *pixels)
{
    for (std::size_t i = 0; i < m_preFrames.size(); ++i) {
        if (m_preFrames[i].page == page && m_preFrames[i].epoch == m_frameEpoch) {
            pixels->swap(m_preFrames[i].pixels);
            m_budget.release(core::kCacheBuffers, m_preFrames[i].bytes);
            m_preFrameBytes -= m_preFrames[i].bytes;
            m_preFrames.erase(m_preFrames.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

std::string NativeReaderEngine::frameKey() const
{
    // Everything that decides the pixels of the frame on screen: the epoch covers layout, theme,
    // font, viewport and window changes; the rest is the position inside the laid-out window.
    std::ostringstream key;
    key << m_frameEpoch << '|';
    if (m_style.paged) {
        key << "p|" << m_currentPage;
    } else {
        key << "s|" << m_scrollWindow.scrollY() << '|' << m_scrollStartIdx;
    }
    return key.str();
}

void NativeReaderEngine::planPreloads(int token)
{
    if (!m_pool || !m_hasContent || (m_session && !m_session->isCurrent(token))) {
        return;
    }
    const core::ProfileLimits limits = m_pool->limits();
    core::PreloadSituation s;
    s.paged = m_style.paged;
    s.lastDir = m_lastDir;
    const int viewportH = m_viewportHeight > 0 ? m_viewportHeight : 1;
    if (m_style.paged) {
        const int count = static_cast<int>(m_pages.size());
        s.pagesAfter = count - 1 - m_currentPage;
        s.pagesBefore = m_currentPage;
        // Keep only the frames of the L1 hot window the profile asks for (core::l1PageWindow).
        const int ahead = limits.preloadAheadPages;
        const int behind = limits.preloadBehindPages;
        const core::PageWindow hot = core::l1PageWindow(
            m_currentPage, count, std::max(ahead, behind));
        trimPreFrames(static_cast<int>(std::max<long>(hot.first, m_currentPage - behind)),
                      static_cast<int>(std::min<long>(hot.last, m_currentPage + ahead)));
    } else {
        // Scroll mode paints on demand: no frames to keep; the window edges still matter.
        trimPreFrames(1, 0);
        const bool moreBelow = m_scrollEndIdx < m_layoutBlocks.size();
        const bool moreAbove = m_scrollStartIdx > 0;
        const int rest = m_scrollWindow.maxScrollY() - m_scrollWindow.scrollY();
        s.pagesAfter = moreBelow ? 99 : (rest > 0 ? (rest + viewportH - 1) / viewportH : 0);
        s.pagesBefore = moreAbove ? 99 : m_scrollWindow.scrollY() / viewportH;
    }
    if (m_isBook && !m_rawBlocks.empty()) {
        s.windowHasNext = m_rawBlocks.back().blockId + 1 < m_chapterFirstBlock + m_chapterBlockCount;
        s.windowHasPrev = m_rawBlocks.front().blockId > m_chapterFirstBlock;
        s.hasNextChapter = m_chapterIndex + 1 < m_chapterHrefs.size();
    }
    // Another visible job is already waiting: it will plan again after it has painted.
    if (m_pool->visibleCount() > 1) {
        return;
    }
    const core::PreloadPlan plan = core::planPreload(limits, s);
    for (int i = 0; i < plan.count; ++i) {
        const int kind = plan.items[i].kind;
        m_pool->submit(new SlotCallJob(this, "preload", QVariant(token), QVariant(kind)),
                       plan.items[i].priority, token,
                       static_cast<unsigned long>(kPreloadGroupBase) + static_cast<unsigned long>(kind));
    }
}

void NativeReaderEngine::preload(int token, int kind)
{
    if (!beginJob(token) || !m_hasContent || shouldYield()) {
        ++m_preloadsAborted;
        return;
    }
    switch (kind) {
    case core::kPreloadPageNext:
        preloadFrame(1);
        break;
    case core::kPreloadPagePrev:
        preloadFrame(-1);
        break;
    case core::kPreloadWindowNext:
        if (!m_rawBlocks.empty()) {
            core::WindowTarget next;
            if (core::boundaryStepTarget(1, m_rawBlocks.front().blockId, m_rawBlocks.back().blockId,
                                         m_chapterFirstBlock, m_chapterBlockCount, &next)) {
                preloadWindow(m_chapterIndex, next);
            }
        }
        break;
    case core::kPreloadWindowPrev:
        if (!m_rawBlocks.empty()) {
            core::WindowTarget prev;
            if (core::boundaryStepTarget(-1, m_rawBlocks.front().blockId, m_rawBlocks.back().blockId,
                                         m_chapterFirstBlock, m_chapterBlockCount, &prev)) {
                preloadWindow(m_chapterIndex, prev);
            }
        }
        break;
    case core::kPreloadChapterNext:
        if (m_isBook && m_chapterIndex + 1 < m_chapterHrefs.size()) {
            preloadWindow(m_chapterIndex + 1, core::WindowTarget::chapterStart());
        }
        break;
    default:
        break;
    }
}

void NativeReaderEngine::preloadFrame(int dir)
{
    if (!m_style.paged || m_pages.empty()) {
        return;
    }
    const int target = m_currentPage + dir;
    if (target < 0 || target >= static_cast<int>(m_pages.size())) {
        return;
    }
    for (std::size_t i = 0; i < m_preFrames.size(); ++i) {
        if (m_preFrames[i].page == target && m_preFrames[i].epoch == m_frameEpoch) {
            return;
        }
    }
    const core::LayoutConfig cfg = core::makeLayoutConfig(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    const unsigned long long bytes = static_cast<unsigned long long>(cfg.viewportWidth) *
        static_cast<unsigned long long>(cfg.viewportHeight) * 4ULL;
    // The buffers category is the only room speculative frames may use; no room, no preload.
    if (!m_budget.tryReserve(core::kCacheBuffers, bytes)) {
        ++m_preloadsAborted;
        return;
    }
    if (shouldYield()) {
        m_budget.release(core::kCacheBuffers, bytes);
        ++m_preloadsAborted;
        return;
    }
    PreFrame frame;
    frame.page = target;
    frame.epoch = m_frameEpoch;
    frame.bytes = bytes;
    renderFrame(m_layoutBlocks, m_pages[static_cast<std::size_t>(target)].lines, cfg,
                core::themeColorsFor(m_style.paper, m_style.paperCustom), &frame.pixels);
    if (isStale()) {
        m_budget.release(core::kCacheBuffers, bytes);
        ++m_preloadsAborted;
        return;
    }
    m_preFrameBytes += bytes;
    m_preFrames.push_back(frame);
    ++m_preloadsDone;
}

bool NativeReaderEngine::preloadWindow(int spineIndex, const core::WindowTarget &wanted)
{
    const core::BbifReader *reader = activeReader();
    if (!reader || !m_isBook || spineIndex < 0) {
        return false;
    }
    const unsigned long chIdx = static_cast<unsigned long>(spineIndex);
    unsigned long firstBlock = 0;
    unsigned long blockCount = 0;
    if (!reader->findChapterRange(chIdx, &firstBlock, &blockCount) || blockCount == 0) {
        return false;
    }
    // Same centre the visible path (loadChapterWindow) would pick, so the window id matches.
    core::ResolvedTarget resolved;
    if (!core::resolveWindowTarget(*reader, chIdx, firstBlock, blockCount, wanted, &resolved)) {
        return false;
    }
    const core::BbifIndexRecord &centerRec = resolved.center;
    const std::string winId = windowId(spineIndex, centerRec.chunkId);
    const std::string layoutKey = core::layoutConfigKey(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    if (winId == m_activeWindowId) {
        return true;
    }
    const WindowState *cached = m_windowCache.peek(winId);
    if (cached && cached->layoutKey == layoutKey) {
        return true;
    }

    WindowState state;
    if (!readWindowBlocks(reader, chIdx, firstBlock, blockCount, centerRec, true, &state)) {
        ++m_preloadsAborted;
        return false;
    }
    const core::LayoutConfig cfg = core::makeLayoutConfig(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    const bool fromDisk = loadLayoutFromDiskFor(centerRec.chunkId, state.rawBlocks, layoutKey,
                                                &state.layoutBlocks);
    if (!fromDisk && !layoutWindowBlocks(reader, state.rawBlocks, state.rawChunkIds,
                                         state.rawCumCodepoints, cfg, true, &state.layoutBlocks)) {
        ++m_preloadsAborted;
        return false;
    }
    // The style or font may have changed while this job waited behind a visible one: the
    // key is checked again so an outdated layout never reaches L2.
    if (isStale() || layoutKey != core::layoutConfigKey(m_fontId, m_style, m_viewportWidth,
                                                        m_viewportHeight)) {
        ++m_preloadsAborted;
        return false;
    }
    state.layoutKey = layoutKey;
    if (!fromDisk) {
        m_layoutDisk.store(m_bookId, core::LayoutCacheKey(utf8(m_generation), centerRec.chunkId,
                                                           layoutKey), state.layoutBlocks);
    }
    const unsigned long long bytes = windowBytes(state);
    m_windowCache.insertSwap(winId, state, bytes);
    ++m_preloadedWindows;
    ++m_preloadsDone;
    return true;
}

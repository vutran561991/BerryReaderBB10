// Chunk-window loading and layout of NativeReaderEngine (split from nativereaderengine.cpp to
// keep each translation unit under ~400 lines): reads `[chunk-1, chunk, chunk+1]` of a chapter
// through the L1/L2/L3 cache tiers and lays it out.
#include "nativereaderengine.h"

#include <QtCore/QElapsedTimer>
#ifdef BR_DEVTOOLS
#include <QtCore/QDebug>
#endif

#include "core/textshaping.h"
#include "sessiontoken.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

#ifdef BR_DEVTOOLS
/**
 * Open-failure diagnostic (numbers only, never titles, hrefs or text). `code`: 1 no reader or
 * negative chapter, 2 no chapter range, 3 zero blocks, 4 window target, 5 chunk read, 6 layout,
 * 7 no chapter with blocks in the travel direction (nothing was loaded).
 * `extra`: code 5 = centre chunk id, code 6 = raw blocks read, otherwise 0.
 */
void logOpenFail(int code, int chapter, unsigned long blocks, int chapters, unsigned long extra)
{
    qWarning("[native] open fail code=%d chapter=%d blocks=%lu chapters=%d extra=%lu", code,
             chapter, blocks, chapters, extra);
}
#define BR_LOG_OPEN_FAIL(code, chapter, blocks, chapters, extra) \
    logOpenFail(code, chapter, blocks, chapters, extra)
#else
#define BR_LOG_OPEN_FAIL(code, chapter, blocks, chapters, extra) ((void)(chapters))
#endif

} // namespace

bool NativeReaderEngine::loadChapterWindow(int spineIndex, const core::WindowTarget &requested,
                                           const QString &fragment)
{
    const core::BbifReader *reader = activeReader();
    const int chapterTotal = m_chapterHrefs.size();
    m_openFail = core::kOpenFailNone;
    if (!reader || spineIndex < 0) {
        BR_LOG_OPEN_FAIL(1, spineIndex, 0UL, chapterTotal, 0UL);
        m_openFail = core::kOpenFailDamaged;
        return false;
    }
    const unsigned long chIdx = static_cast<unsigned long>(spineIndex);
    unsigned long firstBlock = 0;
    unsigned long blockCount = 0;
    if (!reader->findChapterRange(chIdx, &firstBlock, &blockCount)) {
        BR_LOG_OPEN_FAIL(2, spineIndex, 0UL, chapterTotal, 0UL);
        m_openFail = core::kOpenFailNoReadableChapter;
        return false;
    }
    if (blockCount == 0) {
        BR_LOG_OPEN_FAIL(3, spineIndex, 0UL, chapterTotal, 0UL);
        m_openFail = core::kOpenFailNoReadableChapter;
        return false;
    }
    core::WindowTarget wanted = requested;
    if (!fragment.isEmpty()) {
        unsigned long fragBlk = 0;
        unsigned long fragCp = 0;
        if (core::resolveTocFragment(activeToc(), activeChapterHref(spineIndex),
                                     utf8(fragment), &fragBlk, &fragCp)) {
            wanted = core::WindowTarget::block(fragBlk, fragCp);
        }
    }

    core::ResolvedTarget target;
    if (!core::resolveWindowTarget(*reader, chIdx, firstBlock, blockCount, wanted, &target)) {
        BR_LOG_OPEN_FAIL(4, spineIndex, blockCount, chapterTotal, 0UL);
        m_openFail = core::kOpenFailDamaged;
        return false;
    }
    const unsigned long centerChunk = target.center.chunkId;
    const std::string winId = windowId(spineIndex, centerChunk);
    const std::string layoutKey = core::layoutConfigKey(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);

    // The window on screen already is the wanted one (a jump inside it): read nothing.
    if (m_hasContent && winId == m_activeWindowId) {
        m_chapterIndex = spineIndex;
        m_chapterFirstBlock = firstBlock;
        m_chapterBlockCount = blockCount;
        const bool ok = rebuildLayoutAndLocate(target, false);
        if (!ok) {
            BR_LOG_OPEN_FAIL(6, spineIndex, blockCount, chapterTotal,
                             static_cast<unsigned long>(m_rawBlocks.size()));
            m_openFail = core::kOpenFailLayout;
        }
        return ok;
    }

    // L1 -> L2: the window being left stays in memory (within budget) so stepping back is free.
    const std::string previousId = m_activeWindowId;
    const std::string previousKey = m_lastLayoutKey;
    retireActiveWindow();
    if (restoreWindow(winId, layoutKey)) {
        ++m_windowHits;
        m_chapterIndex = spineIndex;
        m_chapterFirstBlock = firstBlock;
        m_chapterBlockCount = blockCount;
        m_hasContent = true;
        const bool ok = rebuildLayoutAndLocate(target, false);
        if (!ok) {
            BR_LOG_OPEN_FAIL(6, spineIndex, blockCount, chapterTotal,
                             static_cast<unsigned long>(m_rawBlocks.size()));
            m_openFail = core::kOpenFailLayout;
        }
        return ok;
    }

    WindowState loaded;
    if (!readWindowBlocks(reader, chIdx, firstBlock, blockCount, target.center, false, &loaded)) {
        BR_LOG_OPEN_FAIL(5, spineIndex, blockCount, chapterTotal, centerChunk);
        m_openFail = core::kOpenFailDamaged;
        return abortWindowLoad(previousId, previousKey);
    }
    m_rawBlocks.swap(loaded.rawBlocks);
    m_rawChunkIds.swap(loaded.rawChunkIds);
    m_rawCumCodepoints.swap(loaded.rawCumCodepoints);
    m_chapterIndex = spineIndex;
    m_chapterFirstBlock = firstBlock;
    m_chapterBlockCount = blockCount;
    m_windowFirstChunk = loaded.firstChunk;
    m_windowLastChunk = loaded.lastChunk;
    m_activeWindowId = winId;
    m_windowCenterChunk = centerChunk;
    m_hasContent = true;
    const bool laid = rebuildLayoutAndLocate(target, true);
    if (!laid) {
        BR_LOG_OPEN_FAIL(6, spineIndex, blockCount, chapterTotal,
                         static_cast<unsigned long>(m_rawBlocks.size()));
        m_openFail = core::kOpenFailLayout;
    }
    return laid;
}

namespace {

/** Block counts straight from the active BBIF index (0 for a chapter with no index record). */
class ReaderBlockCounts : public core::ChapterBlockCounts {
public:
    explicit ReaderBlockCounts(const core::BbifReader *reader) : m_reader(reader) {}

    virtual unsigned long blockCount(int chapter) const
    {
        unsigned long first = 0;
        unsigned long count = 0;
        if (!m_reader || chapter < 0 ||
            !m_reader->findChapterRange(static_cast<unsigned long>(chapter), &first, &count)) {
            return 0UL;
        }
        return count;
    }

private:
    const core::BbifReader *m_reader;
};

} // namespace

bool NativeReaderEngine::loadReadableChapter(int requested, int dir, bool bothWays,
                                             const core::WindowTarget &target,
                                             const QString &fragment, int *loaded)
{
    m_openFail = core::kOpenFailNone;
    if (loaded) {
        *loaded = requested;
    }
    const core::BbifReader *reader = activeReader();
    const int total = m_chapterHrefs.size();
    if (!reader || requested < 0 || requested >= total) {
        // Not a question of empty chapters: the loader logs and classifies it.
        return loadChapterWindow(requested, target, fragment);
    }
    const ReaderBlockCounts counts(reader);
    int step = dir < 0 ? -1 : 1;
    int chapter = core::findReadableChapter(counts, requested, step, total);
    if (chapter < 0 && bothWays) {
        step = -step;
        chapter = core::findReadableChapter(counts, requested, step, total);
    }
    if (chapter < 0) {
        BR_LOG_OPEN_FAIL(7, requested, 0UL, total, dir < 0 ? 0UL : 1UL);
        m_openFail = core::kOpenFailNoReadableChapter;
        return false;
    }
    if (loaded) {
        *loaded = chapter;
    }
    if (chapter == requested) {
        return loadChapterWindow(chapter, target, fragment);
    }
#ifdef BR_DEVTOOLS
    // Numbers only: which chapter was skipped to which.
    qWarning("[native] skipped empty chapter %d -> %d (chapters=%d)", requested, chapter, total);
#endif
    // The block a saved position points at belongs to the empty chapter: open the skipped-to
    // chapter at its start (forward) or its end (backward) instead.
    return loadChapterWindow(chapter,
                             step > 0 ? core::WindowTarget::chapterStart()
                                      : core::WindowTarget::chapterEnd(),
                             QString());
}

/** Context of the cancel check the index reads of one window poll. */
struct NativeReaderEngine::WindowReadCancel {
    const NativeReaderEngine *engine;
    bool speculative;
};

bool NativeReaderEngine::windowReadCancelThunk(void *context)
{
    const WindowReadCancel *c = static_cast<const WindowReadCancel *>(context);
    // A speculative read gives way to visible work; a visible read only to a newer session.
    return c->speculative ? c->engine->shouldYield() : c->engine->isStale();
}

bool NativeReaderEngine::readWindowBlocks(const core::BbifReader *reader, unsigned long chIdx,
                                          unsigned long firstBlock, unsigned long blockCount,
                                          const core::BbifIndexRecord &centerRec, bool speculative,
                                          WindowState *out)
{
    // Only the index records of [chunk-1, chunk, chunk+1] are read, found by binary search, so a
    // jump into the middle or the end of a long chapter does not scan it from its first block.
    std::vector<core::BbifIndexRecord> idxRecs;
    WindowReadCancel cancel;
    cancel.engine = this;
    cancel.speculative = speculative;
    if (!reader->readWindowIndex(firstBlock, blockCount, centerRec.chunkId,
                                 &NativeReaderEngine::windowReadCancelThunk, &cancel, &idxRecs)) {
        return false;
    }
    std::vector<unsigned long long> chunkOffsets;
    std::vector<unsigned long> chunkIds;
    for (std::size_t i = 0; i < idxRecs.size(); ++i) {
        if (chunkIds.empty() || chunkIds.back() != idxRecs[i].chunkId) {
            chunkIds.push_back(idxRecs[i].chunkId);
            chunkOffsets.push_back(idxRecs[i].chunkFileOffset);
        }
    }

    out->rawBlocks.clear();
    out->rawChunkIds.clear();
    out->rawCumCodepoints.clear();
    std::size_t idxCursor = 0;
    for (std::size_t c = 0; c < chunkOffsets.size(); ++c) {
        core::BbifChunkHeader hdr;
        std::vector<core::BbifBlockData> chunkBlocks;
        // A speculative read gives way to visible work at every chunk.
        if (isStale() || (speculative && shouldYield()) ||
            !reader->readChunkAt(chunkOffsets[c], &hdr, &chunkBlocks)) {
            return false;
        }
        for (std::size_t b = 0; b < chunkBlocks.size(); ++b) {
            if (chunkBlocks[b].chapterIndex != chIdx) {
                continue;
            }
            while (idxCursor < idxRecs.size() && idxRecs[idxCursor].blockId < chunkBlocks[b].blockId) {
                ++idxCursor;
            }
            const unsigned long cumCp = (idxCursor < idxRecs.size() &&
                idxRecs[idxCursor].blockId == chunkBlocks[b].blockId)
                ? idxRecs[idxCursor].cumCodepoints : 0UL;
            out->rawBlocks.push_back(chunkBlocks[b]);
            out->rawChunkIds.push_back(chunkIds[c]);
            out->rawCumCodepoints.push_back(cumCp);
        }
    }
    out->firstChunk = chunkIds.empty() ? 0UL : chunkIds.front();
    out->lastChunk = chunkIds.empty() ? 0UL : chunkIds.back();
    out->centerChunk = centerRec.chunkId;
    return true;
}

bool NativeReaderEngine::layoutWindowBlocks(const core::BbifReader *reader,
                                            const std::vector<core::BbifBlockData> &raw,
                                            const std::vector<unsigned long> &chunkIds,
                                            const std::vector<unsigned long> &cumCodepoints,
                                            const core::LayoutConfig &config, bool speculative,
                                            std::vector<core::LayoutBlock> *out)
{
    core::TextLayout layout(&m_bidi, &m_lineBreaker, &m_shaper);
    if (m_isBook) {
        std::vector<core::LayoutResourceSize> resSizes;
        const std::vector<core::BbifResourceEntry> &res = m_store.manifest().resources;
        resSizes.reserve(res.size());
        for (std::size_t i = 0; i < res.size(); ++i) {
            resSizes.push_back(core::LayoutResourceSize(res[i].id, res[i].width, res[i].height));
        }
        layout.setResourceSizes(resSizes);
    }
    if (speculative) {
        // The shaping itself cannot be interrupted, but between blocks a preload yields.
        layout.setCancelCheck(&NativeReaderEngine::yieldThunk, this);
    }
    return layout.layoutChunkWindow(raw, chunkIds, cumCodepoints, reader->styles(), config, out);
}

bool NativeReaderEngine::abortWindowLoad(const std::string &previousId,
                                         const std::string &previousKey)
{
    // Nothing of the new window is kept; put the window that was on screen back if L2 still has it.
    invalidatePreloads();
    m_rawBlocks.clear();
    m_rawChunkIds.clear();
    m_rawCumCodepoints.clear();
    m_activeWindowId.clear();
    m_hasContent = !previousId.empty() && restoreWindow(previousId, previousKey);
    return false;
}

bool NativeReaderEngine::rebuildLayoutAndLocate(const core::ResolvedTarget &target,
                                                bool forceRelayout)
{
    const core::BbifReader *reader = activeReader();
    if (!reader || !m_hasContent) {
        return false;
    }
    const core::LayoutConfig cfg = core::makeLayoutConfig(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    const std::string key = core::layoutConfigKey(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);

    // Pages are about to change (or be rebuilt): no frame painted for the old ones may be shown.
    invalidatePreloads();
    if (forceRelayout || key != m_lastLayoutKey) {
        // L3: a window laid out before (same generation, chunk and config) comes from disk.
        if (!(m_isBook && loadLayoutFromDisk(key))) {
#ifdef BR_DEVTOOLS
            QElapsedTimer layoutClock;
            layoutClock.start();
#endif
            if (!layoutWindowBlocks(reader, m_rawBlocks, m_rawChunkIds, m_rawCumCodepoints, cfg,
                                    false, &m_layoutBlocks)) {
                return false;
            }
#ifdef BR_DEVTOOLS
            m_lastLayoutMs = layoutClock.elapsed();
#endif
            // Written after the frame is out (paintAndEmit), so the first page is not delayed.
            m_pendingStoreKey = m_isBook ? key : std::string();
        }
        m_lastLayoutKey = key;
        reserveActiveBytes();
    }

    if (m_style.paged) {
        // Position-anchored pages: a page starts exactly at the target line, so a window that
        // replaces the previous one continues where it stopped.
        if (!core::buildPagesForTarget(m_layoutBlocks, cfg, target, &m_pages, &m_currentPage)) {
            return false;
        }
    } else {
        initScrollWindow(target);
    }
    return true;
}

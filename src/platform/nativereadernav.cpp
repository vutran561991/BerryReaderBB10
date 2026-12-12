// Navigation, style, font, and viewport-resize commands for NativeReaderEngine
// (split from nativereaderengine.cpp to keep each translation unit under ~400 lines).
#include "nativereaderengine.h"

#include <QtCore/QUrl>

#include "core/fontcatalog.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

void NativeReaderEngine::goToChapter(int token, const QVariantMap &params)
{
    if (!beginJob(token) || !m_isBook || !m_store.isOpen()) {
        return;
    }
    const int spineIndex = params.value("spineIndex").toInt();
    const bool hasBbifRestore = params.value("hasRestore").toBool();
    const unsigned long restoreBlockId =
        static_cast<unsigned long>(params.value("restoreBlockId").toULongLong());
    const unsigned long restoreCpOffset =
        static_cast<unsigned long>(params.value("restoreCpOffset").toULongLong());
    const bool atEnd = params.value("atEnd").toBool();
    const QString fragment = params.value("fragment").toString();

    // "Open the chapter" is its own request: a chapter that starts with images opens on the first image.
    core::WindowTarget target = core::WindowTarget::chapterStart();
    if (atEnd) {
        target = core::WindowTarget::chapterEnd();
    } else if (hasBbifRestore) {
        target = core::WindowTarget::block(restoreBlockId, restoreCpOffset);
    }
    // Next goes forward, previous goes backward: an empty chapter is skipped in the travel direction.
    const int dir = (m_hasContent && spineIndex < m_chapterIndex) ? -1 : 1;
    if (!loadReadableChapter(spineIndex, dir, false, target, fragment, 0)) {
        if (m_openFail == core::kOpenFailNoReadableChapter && m_hasContent) {
            // Nothing readable that way (the last or first chapters are empty): nothing was
            // unloaded, so the page on screen stays. The edge is not reported again ("none"), or
            // the session would ask for the same neighbour in a loop.
            paintAndEmit(token, "none", false);
            return;
        }
        emit openFailed(token, QString::fromLatin1(core::openFailReason(m_openFail)));
        return;
    }
    paintAndEmit(token, "none", true);
}

void NativeReaderEngine::goToFragment(int token, const QString &fragment)
{
    if (!beginJob(token) || !m_hasContent) return;
    if (fragment.isEmpty()) {
        loadChapterWindow(m_chapterIndex, core::WindowTarget::chapterStart(), QString());
        paintAndEmit(token, "none", false);
        return;
    }
    unsigned long blk = 0;
    unsigned long cp = 0;
    if (core::resolveTocFragment(activeToc(), activeChapterHref(m_chapterIndex),
                                 utf8(fragment), &blk, &cp)) {
        loadChapterWindow(m_chapterIndex, core::WindowTarget::block(blk, cp), QString());
        paintAndEmit(token, "none", false);
    }
}

void NativeReaderEngine::goToLegacyAnchor(int token, const QVariantMap &params)
{
    if (!beginJob(token) || !m_hasContent || !m_isBook || !m_store.isOpen()) return;
    const core::Anchor legacy = core::makeAnchor(
        utf8(params.value("chapterHref").toString()), params.value("spineIndex").toInt(),
        params.value("charOffset").toInt(), utf8(params.value("snippet").toString()),
        utf8(params.value("contentVersion").toString()));
    const core::BbifRemapResult remapped = core::remapLegacyAnchor(
        legacy, utf8(m_generation), m_store);
    if (!remapped.ok) return;
    loadChapterWindow(remapped.anchor.spineIndex,
                      core::WindowTarget::block(remapped.anchor.blockId,
                                                remapped.anchor.codepointOffset), QString());
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::goToBbifAnchor(int token, const QVariantMap &params)
{
    if (!beginJob(token) || !m_hasContent) return;
    const QString generation = params.value("generation").toString();
    const int spineIndex = params.value("spineIndex").toInt();
    const unsigned long blockId =
        static_cast<unsigned long>(params.value("blockId").toULongLong());
    const unsigned long codepointOffset =
        static_cast<unsigned long>(params.value("codepointOffset").toULongLong());
    if (!generation.isEmpty() && generation != m_generation) return;
    if (spineIndex == m_chapterIndex && !m_rawBlocks.empty() &&
        blockId >= m_rawBlocks.front().blockId &&
        blockId <= m_rawBlocks.back().blockId) {
        if (m_style.paged) {
            // Pages are position-anchored, so the pages on hand may have been chained from another
            // place since this anchor was taken (a bookmark is the start of the page it was added
            // on). Re-paginate around the anchor so its line is the first of the page; the layout
            // key is unchanged, so only the page slices are rebuilt (BUG-3, device run 2026-12-03).
            if (!rebuildLayoutAndLocate(core::ResolvedTarget::at(blockId, codepointOffset),
                                        false)) {
                m_currentPage = core::Paginator().findPageForLocation(
                    m_pages, m_layoutBlocks, blockId, codepointOffset);
            }
        } else if (m_scrollStartIdx < m_scrollEndIdx && m_scrollEndIdx <= m_layoutBlocks.size() &&
                   blockId >= m_layoutBlocks[m_scrollStartIdx].blockId &&
                   blockId <= m_layoutBlocks[m_scrollEndIdx - 1].blockId) {
            m_scrollWindow.jumpTo(blockId, codepointOffset);
        } else {
            initScrollWindow(core::ResolvedTarget::at(blockId, codepointOffset));
        }
    } else {
        loadChapterWindow(spineIndex, core::WindowTarget::block(blockId, codepointOffset),
                          QString());
    }
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::goToOffset(int token, int offset)
{
    if (!beginJob(token) || !m_hasContent) return;
    // `offset` counts characters from the start of the chapter, not inside a block: the window
    // resolves it to the block that holds it and the offset inside that block.
    const unsigned long cp = offset > 0 ? static_cast<unsigned long>(offset) : 0UL;
    if (offset >= core::kAnchorMaxOffset) {
        loadChapterWindow(m_chapterIndex, core::WindowTarget::chapterEnd(), QString());
    } else {
        loadChapterWindow(m_chapterIndex, core::WindowTarget::chapterOffset(cp), QString());
    }
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::initScrollWindow(const core::ResolvedTarget &target)
{
    const bool atEnd = (target.kind == core::kTargetChapterEnd);
    const unsigned long targetBlockId = target.blockId;
    const unsigned long targetCpOffset = target.offset;
    const core::LayoutConfig cfg = core::makeLayoutConfig(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    m_scrollWindow.reset(cfg.viewportHeight, cfg.marginPx);
    m_scrollStartIdx = 0;
    m_scrollEndIdx = 0;
    if (m_layoutBlocks.empty()) {
        return;
    }
    const std::size_t total = m_layoutBlocks.size();
    if (total <= core::kMaxScrollWindowBlocks) {
        m_scrollStartIdx = 0;
        m_scrollEndIdx = total;
        m_scrollWindow.setBlocks(m_layoutBlocks);
    } else if (atEnd) {
        m_scrollEndIdx = total;
        m_scrollStartIdx = total - core::kMaxScrollWindowBlocks;
        const std::vector<core::LayoutBlock> slice(
            m_layoutBlocks.begin() + static_cast<std::ptrdiff_t>(m_scrollStartIdx),
            m_layoutBlocks.begin() + static_cast<std::ptrdiff_t>(m_scrollEndIdx));
        m_scrollWindow.setBlocks(slice);
    } else {
        std::size_t targetIdx = 0;
        std::size_t dummyLine = 0;
        core::Paginator::locateBlockAndLine(m_layoutBlocks, targetBlockId,
                                            targetCpOffset, &targetIdx, &dummyLine);
        const std::size_t half = core::kMaxScrollWindowBlocks / 2;
        std::size_t startIdx = targetIdx > half ? (targetIdx - half) : 0;
        if (startIdx + core::kMaxScrollWindowBlocks > total) {
            startIdx = total - core::kMaxScrollWindowBlocks;
        }
        m_scrollStartIdx = startIdx;
        m_scrollEndIdx = startIdx + core::kMaxScrollWindowBlocks;
        const std::vector<core::LayoutBlock> slice(
            m_layoutBlocks.begin() + static_cast<std::ptrdiff_t>(m_scrollStartIdx),
            m_layoutBlocks.begin() + static_cast<std::ptrdiff_t>(m_scrollEndIdx));
        m_scrollWindow.setBlocks(slice);
    }
    if (atEnd) {
        m_scrollWindow.scrollBy(m_scrollWindow.maxScrollY(), 0);
    } else {
        m_scrollWindow.jumpTo(targetBlockId, targetCpOffset);
    }
}

void NativeReaderEngine::slideScrollWindowForDelta(int deltaY)
{
    if (deltaY > 0) {
        while (m_scrollEndIdx < m_layoutBlocks.size() &&
               m_scrollWindow.scrollY() + deltaY > m_scrollWindow.maxScrollY()) {
            m_scrollWindow.appendBlock(m_layoutBlocks[m_scrollEndIdx]);
            ++m_scrollEndIdx;
            m_scrollStartIdx = m_scrollEndIdx -
                static_cast<std::size_t>(m_scrollWindow.blockCount());
        }
    } else if (deltaY < 0) {
        while (m_scrollStartIdx > 0 && m_scrollWindow.scrollY() + deltaY < 0) {
            --m_scrollStartIdx;
            m_scrollWindow.prependBlock(m_layoutBlocks[m_scrollStartIdx]);
            m_scrollEndIdx = m_scrollStartIdx +
                static_cast<std::size_t>(m_scrollWindow.blockCount());
        }
    }
}

void NativeReaderEngine::scrollScrollWindow(int deltaY, QString *outEdge)
{
    *outEdge = "none";
    slideScrollWindowForDelta(deltaY);
    std::string edgeStr;
    const int before = m_scrollWindow.scrollY();
    m_scrollWindow.scrollBy(deltaY, &edgeStr);
    // ScrollWindow reports an edge only when it was already there, so a scroll that is cut short
    // by the edge returns "none" with part of the distance undone. That part (or the whole delta
    // when the edge was already reached) is what the next window still has to scroll: the distance
    // asked for is neither dropped nor doubled across the window boundary.
    const int remainder = core::scrollRemainder(deltaY, before, m_scrollWindow.scrollY());
    const bool hitEnd = (edgeStr == "end") || (deltaY > 0 && remainder != 0);
    const bool hitStart = (edgeStr == "start") || (deltaY < 0 && remainder != 0);
    if (hitEnd) {
        if (stepChunkOrChapter(1)) {
            slideScrollWindowForDelta(remainder);
            m_scrollWindow.scrollBy(remainder, &edgeStr);
        } else if (edgeStr == "end") {
            *outEdge = "end";
        }
    } else if (hitStart) {
        if (stepChunkOrChapter(-1)) {
            slideScrollWindowForDelta(remainder);
            m_scrollWindow.scrollBy(remainder, &edgeStr);
        } else if (edgeStr == "start") {
            *outEdge = "start";
        }
    }
}

bool NativeReaderEngine::stepChunkOrChapter(int dir)
{
    if (m_rawBlocks.empty()) return false;
    const unsigned long oldFirstBlk = m_rawBlocks.front().blockId;
    const unsigned long oldLastBlk = m_rawBlocks.back().blockId;
    core::WindowTarget target;
    if (!core::boundaryStepTarget(dir, oldFirstBlk, oldLastBlk, m_chapterFirstBlock,
                                  m_chapterBlockCount, &target)) {
        return false;
    }
    // Forward: the page that starts at the block after the window. Backward: the page that ends
    // right before the first line of the window the reader is leaving, so no line repeats or is lost.
    if (!loadChapterWindow(m_chapterIndex, target, QString())) {
        return false;
    }
    if (!m_style.paged) {
        if (dir > 0) {
            m_scrollWindow.jumpToViewportBottomAt(target.blockId);
        } else {
            m_scrollWindow.jumpTo(oldFirstBlk, 0UL);
        }
    }
    return true;
}

void NativeReaderEngine::move(int token, int dir, int inputTag)
{
    if (!beginJob(token) || !m_hasContent) return;
    m_frameInputTag = inputTag;
    m_lastDir = dir < 0 ? -1 : 1;
    QString edge = "none";
    if (m_style.paged) {
        const int next = m_currentPage + (dir < 0 ? -1 : 1);
        if (next < 0) {
            if (!stepChunkOrChapter(-1)) {
                m_currentPage = 0;
                edge = "start";
            }
        } else if (next >= static_cast<int>(m_pages.size())) {
            if (!stepChunkOrChapter(1)) {
                m_currentPage = m_pages.empty() ? 0 : static_cast<int>(m_pages.size()) - 1;
                edge = "end";
            }
        } else {
            m_currentPage = next;
        }
    } else {
        const int step = (m_viewportHeight * 9) / 10;
        const int delta = (dir < 0 ? -1 : 1) * (step > 20 ? step : 20);
        scrollScrollWindow(delta, &edge);
    }
    paintAndEmit(token, edge, false);
}

void NativeReaderEngine::scrollBy(int token, int deltaY, int inputTag)
{
    if (!beginJob(token) || !m_hasContent || m_style.paged || deltaY == 0) return;
    m_frameInputTag = inputTag;
    m_lastDir = deltaY < 0 ? -1 : 1;
    QString edge = "none";
    scrollScrollWindow(deltaY, &edge);
    paintAndEmit(token, edge, false);
}

void NativeReaderEngine::repaint(int token)
{
    if (!beginJob(token) || !m_hasContent) return;
    // Forget what was "shown": the next frame carries its pixels again.
    m_lastShownKey.clear();
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::setStyle(int token, const QVariantMap &params)
{
    unsigned long curBlk = m_chapterFirstBlock;
    unsigned long curCp = 0;
    if (m_hasContent) {
        if (m_style.paged && !m_pages.empty() && m_currentPage >= 0 &&
            m_currentPage < static_cast<int>(m_pages.size())) {
            curBlk = m_pages[m_currentPage].startBlockId;
            curCp = m_pages[m_currentPage].startCodepoint;
        } else if (!m_style.paged) {
            m_scrollWindow.currentLocation(&curBlk, &curCp, 0);
        }
    }
    const bool paged = params.value("paged").toBool();
    core::ReaderStyle nextStyle = m_style;
    nextStyle.fontSize = params.value("fontSize").toInt();
    nextStyle.lineHeightPct = params.value("lineHeightPct").toInt();
    nextStyle.marginPx = params.value("marginPx").toInt();
    nextStyle.align = utf8(params.value("align").toString());
    nextStyle.paper = utf8(params.value("paper").toString());
    nextStyle.paperCustom = utf8(params.value("paperCustom").toString());
    nextStyle.paragraphSpacing = utf8(params.value("paragraphSpacing").toString());
    nextStyle.firstLineIndent = utf8(params.value("firstLineIndent").toString());
    nextStyle.paged = paged;
    const bool modeChanged = (m_style.paged != paged);
    m_style = core::clampReaderStyle(nextStyle);
    m_style.paged = paged;
    // A paper change keeps the geometry (no relayout) but every painted frame is out of date.
    invalidatePreloads();
    // The style is kept even for a stale command (the next session needs it); only the
    // relayout and the repaint of a closed or switched book are skipped.
    if (!m_hasContent || !beginJob(token)) return;
    const std::string newKey = core::layoutConfigKey(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    if (newKey != m_lastLayoutKey || modeChanged) {
        rebuildLayoutAndLocate(core::ResolvedTarget::at(curBlk, curCp), false);
    }
    // Paper-only changes skip rebuildLayoutAndLocate and repaint directly!
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::registerCustomFontFromUrl(const QString &fontId, const QString &fileUrl)
{
    if (fontId.isEmpty() || fileUrl.isEmpty()) return;
    const QString local = QUrl(fileUrl).toLocalFile();
    if (!local.isEmpty()) {
        m_shaper.setCustomFontFile(utf8(fontId), utf8(local));
    }
}

void NativeReaderEngine::setFont(int token, const QString &fontId, const QString &customFilePath)
{
    registerCustomFontFromUrl(fontId, customFilePath);
    const std::string nextId = fontId.isEmpty() ? std::string(core::kDefaultFontId) : utf8(fontId);
    if (nextId == m_fontId && customFilePath.isEmpty()) return;
    unsigned long curBlk = m_chapterFirstBlock;
    unsigned long curCp = 0;
    if (m_hasContent) {
        if (m_style.paged && !m_pages.empty()) {
            curBlk = m_pages[m_currentPage].startBlockId;
            curCp = m_pages[m_currentPage].startCodepoint;
        } else {
            m_scrollWindow.currentLocation(&curBlk, &curCp, 0);
        }
    }
    m_fontId = nextId;
    invalidatePreloads();
    m_glyphCache.clearUnpinned();
    if (!m_hasContent || !beginJob(token)) return;
    rebuildLayoutAndLocate(core::ResolvedTarget::at(curBlk, curCp), true);
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::setViewportSize(int token, int width, int height)
{
    if (width < core::kMinViewportSide || height < core::kMinViewportSide) return;
    if (width == m_viewportWidth && height == m_viewportHeight) return;
    unsigned long curBlk = m_chapterFirstBlock;
    unsigned long curCp = 0;
    if (m_hasContent) {
        if (m_style.paged && !m_pages.empty()) {
            curBlk = m_pages[m_currentPage].startBlockId;
            curCp = m_pages[m_currentPage].startCodepoint;
        } else {
            m_scrollWindow.currentLocation(&curBlk, &curCp, 0);
        }
    }
    m_viewportWidth = width;
    m_viewportHeight = height;
    invalidatePreloads();
    if (!m_hasContent || !beginJob(token)) return;
    rebuildLayoutAndLocate(core::ResolvedTarget::at(curBlk, curCp), true);
    paintAndEmit(token, "none", false);
}

void NativeReaderEngine::relayout(int token)
{
    if (!beginJob(token) || !m_hasContent) return;
    unsigned long curBlk = m_chapterFirstBlock;
    unsigned long curCp = 0;
    if (m_style.paged && !m_pages.empty()) {
        curBlk = m_pages[m_currentPage].startBlockId;
        curCp = m_pages[m_currentPage].startCodepoint;
    } else {
        m_scrollWindow.currentLocation(&curBlk, &curCp, 0);
    }
    rebuildLayoutAndLocate(core::ResolvedTarget::at(curBlk, curCp), true);
    paintAndEmit(token, "none", false);
}
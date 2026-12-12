// Bounded active-block ScrollWindow implementation (split from paginator.cpp to keep
// each translation unit focused and concise).
#include "paginator.h"

namespace berryreader {
namespace core {

ScrollWindow::ScrollWindow()
    : m_viewportHeight(800)
    , m_marginPx(20)
    , m_scrollY(0)
    , m_totalHeight(0)
{
}

void ScrollWindow::reset(int viewportHeight, int marginPx)
{
    m_viewportHeight = viewportHeight < kMinViewportSide ? kMinViewportSide : viewportHeight;
    m_marginPx = marginPx < 0 ? 0 : marginPx;
    m_scrollY = 0;
    m_blocks.clear();
    m_blockTops.clear();
    m_totalHeight = 0;
}

int ScrollWindow::interBlockGap(std::size_t prevIdx, std::size_t nextIdx) const
{
    const int a = m_blocks[prevIdx].marginBottomPx;
    const int b = m_blocks[nextIdx].marginTopPx;
    return a > b ? a : b;
}

void ScrollWindow::recomputeOffsets()
{
    m_blockTops.resize(m_blocks.size());
    int y = m_marginPx;
    for (std::size_t i = 0; i < m_blocks.size(); ++i) {
        if (i > 0) {
            y += interBlockGap(i - 1, i);
        }
        m_blockTops[i] = y;
        y += m_blocks[i].totalHeightPx;
    }
    m_totalHeight = m_blocks.empty() ? 0 : (y + m_marginPx);
    const int maxY = maxScrollY();
    if (m_scrollY > maxY) {
        m_scrollY = maxY;
    }
    if (m_scrollY < 0) {
        m_scrollY = 0;
    }
}

void ScrollWindow::setBlocks(const std::vector<LayoutBlock> &blocks)
{
    m_blocks.clear();
    const std::size_t count = blocks.size() <= kMaxScrollWindowBlocks
        ? blocks.size() : kMaxScrollWindowBlocks;
    m_blocks.assign(blocks.begin(), blocks.begin() + static_cast<std::ptrdiff_t>(count));
    m_scrollY = 0;
    recomputeOffsets();
}

void ScrollWindow::prependBlock(const LayoutBlock &block)
{
    const int oldFirstTop = m_blockTops.empty() ? m_marginPx : m_blockTops[0];
    m_blocks.insert(m_blocks.begin(), block);
    if (m_blocks.size() > kMaxScrollWindowBlocks) {
        m_blocks.pop_back();
    }
    recomputeOffsets();
    const int newSecondTop = m_blockTops.size() > 1 ? m_blockTops[1] : oldFirstTop;
    const int delta = newSecondTop - oldFirstTop;
    if (delta > 0) {
        m_scrollY += delta;
    }
    const int maxY = maxScrollY();
    if (m_scrollY > maxY) {
        m_scrollY = maxY;
    }
}

void ScrollWindow::appendBlock(const LayoutBlock &block)
{
    m_blocks.push_back(block);
    if (m_blocks.size() > kMaxScrollWindowBlocks && m_blocks.size() > 1) {
        const int oldSecondTop = m_blockTops.size() > 1 ? m_blockTops[1] : m_marginPx;
        const int oldFirstTop = m_blockTops.empty() ? m_marginPx : m_blockTops[0];
        const int removedSpan = oldSecondTop - oldFirstTop;
        m_blocks.erase(m_blocks.begin());
        m_scrollY -= removedSpan;
        if (m_scrollY < 0) {
            m_scrollY = 0;
        }
    }
    recomputeOffsets();
}

bool ScrollWindow::jumpTo(unsigned long blockId, unsigned long codepointOffset)
{
    if (m_blocks.empty()) {
        return false;
    }
    std::size_t bIdx = 0;
    std::size_t lIdx = 0;
    Paginator::locateBlockAndLine(m_blocks, blockId, codepointOffset, &bIdx, &lIdx);
    int targetY = m_blockTops[bIdx];
    if (lIdx < m_blocks[bIdx].lines.size()) {
        targetY += m_blocks[bIdx].lines[lIdx].yOffsetPx;
    }
    targetY -= m_marginPx;
    if (targetY < 0) {
        targetY = 0;
    }
    const int maxY = maxScrollY();
    m_scrollY = targetY > maxY ? maxY : targetY;
    return true;
}

bool ScrollWindow::jumpToViewportBottomAt(unsigned long blockId)
{
    if (m_blocks.empty()) {
        return false;
    }
    std::size_t bIdx = 0;
    std::size_t lIdx = 0;
    Paginator::locateBlockAndLine(m_blocks, blockId, 0UL, &bIdx, &lIdx);
    int targetY = m_blockTops[bIdx] - m_viewportHeight;
    if (targetY < 0) {
        targetY = 0;
    }
    const int maxY = maxScrollY();
    m_scrollY = targetY > maxY ? maxY : targetY;
    return true;
}

int ScrollWindow::scrollBy(int deltaY, std::string *outEdge)
{
    if (outEdge != 0) {
        *outEdge = "none";
    }
    const int maxY = maxScrollY();
    if (deltaY < 0 && m_scrollY <= 0) {
        if (outEdge != 0) *outEdge = "start";
        return 0;
    }
    if (deltaY > 0 && m_scrollY >= maxY) {
        if (outEdge != 0) *outEdge = "end";
        return m_scrollY;
    }
    m_scrollY += deltaY;
    if (m_scrollY <= 0) {
        m_scrollY = 0;
    } else if (m_scrollY >= maxY) {
        m_scrollY = maxY;
    }
    return m_scrollY;
}

int ScrollWindow::totalHeightPx() const
{
    return m_totalHeight;
}

int ScrollWindow::maxScrollY() const
{
    const int avail = m_totalHeight - m_viewportHeight;
    return avail > 0 ? avail : 0;
}

const LayoutBlock *ScrollWindow::blockAt(std::size_t idx) const
{
    return idx < m_blocks.size() ? &m_blocks[idx] : 0;
}

int ScrollWindow::blockStartY(std::size_t idx) const
{
    return idx < m_blockTops.size() ? m_blockTops[idx] : 0;
}

bool ScrollWindow::currentLocation(unsigned long *blockId, unsigned long *codepointOffset,
                                   unsigned long *cumCodepoints) const
{
    if (m_blocks.empty()) {
        return false;
    }
    const int viewTop = m_scrollY + m_marginPx;
    for (std::size_t b = 0; b < m_blocks.size(); ++b) {
        const int bTop = m_blockTops[b];
        const std::vector<LayoutLine> &lines = m_blocks[b].lines;
        for (std::size_t l = 0; l < lines.size(); ++l) {
            const int lBottom = bTop + lines[l].yOffsetPx + lines[l].heightPx;
            if (lBottom > viewTop) {
                if (blockId) *blockId = m_blocks[b].blockId;
                if (codepointOffset) *codepointOffset = lines[l].startCodepoint;
                if (cumCodepoints) *cumCodepoints = m_blocks[b].cumCodepoints;
                return true;
            }
        }
    }
    const LayoutBlock &last = m_blocks.back();
    if (blockId) *blockId = last.blockId;
    if (codepointOffset) {
        *codepointOffset = last.lines.empty() ? 0UL : last.lines.back().startCodepoint;
    }
    if (cumCodepoints) *cumCodepoints = last.cumCodepoints;
    return true;
}

void ScrollWindow::visibleLines(std::vector<PageLineSlice> *out) const
{
    if (out == 0) {
        return;
    }
    out->clear();
    const int winTop = m_scrollY;
    const int winBottom = m_scrollY + m_viewportHeight;
    for (std::size_t b = 0; b < m_blocks.size(); ++b) {
        const int bTop = m_blockTops[b];
        const int bBottom = bTop + m_blocks[b].totalHeightPx;
        if (bBottom <= winTop || bTop >= winBottom) {
            continue;
        }
        const std::vector<LayoutLine> &lines = m_blocks[b].lines;
        for (std::size_t l = 0; l < lines.size(); ++l) {
            const int lTop = bTop + lines[l].yOffsetPx;
            const int lBottom = lTop + lines[l].heightPx;
            if (lBottom > winTop && lTop < winBottom) {
                out->push_back(PageLineSlice(b, l, lTop - winTop));
            }
        }
    }
}

} // namespace core
} // namespace berryreader
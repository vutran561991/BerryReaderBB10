// Position-anchored pagination (split from paginator.cpp). The pages are
// packed from a line outwards instead of from the first line of the window, so a window that is
// replaced while the reader turns pages continues exactly where the previous one stopped.
#include "paginator.h"

namespace berryreader {
namespace core {

namespace {

struct FlatLine {
    std::size_t block;
    std::size_t line;
};

/** Every line of every block in reading order (blocks without lines contribute nothing). */
class LineIndex
{
public:
    LineIndex(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config)
        : m_blocks(blocks), m_contentH(config.contentHeight()), m_topBase(config.marginPx)
    {
        m_firstOfBlock.resize(blocks.size() + 1, 0);
        for (std::size_t b = 0; b < blocks.size(); ++b) {
            m_firstOfBlock[b] = m_flat.size();
            for (std::size_t l = 0; l < blocks[b].lines.size(); ++l) {
                FlatLine fl;
                fl.block = b;
                fl.line = l;
                m_flat.push_back(fl);
            }
        }
        m_firstOfBlock[blocks.size()] = m_flat.size();
    }

    std::size_t size() const { return m_flat.size(); }

    /** Index of the line that holds `(blockId, codepointOffset)`. */
    std::size_t find(unsigned long blockId, unsigned long codepointOffset) const
    {
        std::size_t b = 0;
        std::size_t l = 0;
        Paginator::locateBlockAndLine(m_blocks, blockId, codepointOffset, &b, &l);
        if (b >= m_blocks.size()) {
            return m_flat.empty() ? 0 : m_flat.size() - 1;
        }
        const std::size_t idx = m_firstOfBlock[b] + (m_blocks[b].lines.empty() ? 0 : l);
        return idx < m_flat.size() ? idx : (m_flat.empty() ? 0 : m_flat.size() - 1);
    }

    /** Space between line i-1 and line i: only between two blocks. */
    int gapBefore(std::size_t i) const
    {
        if (i == 0 || m_flat[i].line != 0) {
            return 0;
        }
        const int bottom = m_blocks[m_flat[i - 1].block].marginBottomPx;
        const int top = m_blocks[m_flat[i].block].marginTopPx;
        return bottom > top ? bottom : top;
    }

    int height(std::size_t i) const
    {
        return m_blocks[m_flat[i].block].lines[m_flat[i].line].heightPx;
    }

    /** First line index after the greedy forward fill that starts at line `s`. */
    std::size_t endForward(std::size_t s) const
    {
        int y = 0;
        std::size_t i = s;
        while (i < m_flat.size()) {
            const int placeY = i > s ? y + gapBefore(i) : 0;
            if (i > s && placeY + height(i) > m_contentH) {
                break;
            }
            y = placeY + height(i);
            ++i;
        }
        return i;
    }

    /** First line of the greedy backward fill that ends before line `e` (exclusive end). */
    std::size_t startBackward(std::size_t e) const
    {
        int total = 0;
        std::size_t s = e;
        for (std::size_t i = e; i > 0; --i) {
            const std::size_t line = i - 1;
            const int add = height(line) + (line + 1 < e ? gapBefore(line + 1) : 0);
            if (s < e && total + add > m_contentH) {
                break;
            }
            total += add;
            s = line;
        }
        return s;
    }

    /** The page made of lines [s, e), with the draw positions the forward packer uses. */
    PageSlice page(std::size_t s, std::size_t e) const
    {
        PageSlice pg;
        int y = 0;
        for (std::size_t i = s; i < e; ++i) {
            const FlatLine &fl = m_flat[i];
            const LayoutBlock &blk = m_blocks[fl.block];
            const LayoutLine &line = blk.lines[fl.line];
            const int placeY = i > s ? y + gapBefore(i) : 0;
            if (pg.lines.empty()) {
                pg.startBlockId = blk.blockId;
                pg.startCodepoint = line.startCodepoint;
            }
            pg.endBlockId = blk.blockId;
            pg.endCodepoint = line.startCodepoint + line.codepointCount;
            pg.lines.push_back(PageLineSlice(fl.block, fl.line, m_topBase + placeY));
            y = placeY + line.heightPx;
        }
        return pg;
    }

private:
    const std::vector<LayoutBlock> &m_blocks;
    int m_contentH;
    int m_topBase;
    std::vector<FlatLine> m_flat;
    std::vector<std::size_t> m_firstOfBlock;
};

/** Pages before line `anchor` (backward chain, oldest first) then from `anchor` on (forward). */
void chainPages(const LineIndex &idx, std::size_t anchor, std::vector<PageSlice> *pages,
                int *beforeCount)
{
    std::vector<PageSlice> before;
    std::size_t e = anchor;
    while (e > 0) {
        const std::size_t s = idx.startBackward(e);
        before.push_back(idx.page(s, e));
        e = s;
    }
    pages->clear();
    for (std::size_t i = before.size(); i > 0; --i) {
        pages->push_back(before[i - 1]);
    }
    *beforeCount = static_cast<int>(before.size());
    std::size_t s = anchor;
    while (s < idx.size()) {
        const std::size_t e2 = idx.endForward(s);
        pages->push_back(idx.page(s, e2));
        s = e2;
    }
}

} // namespace

bool Paginator::buildPagesAround(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                                 unsigned long blockId, unsigned long codepointOffset,
                                 std::vector<PageSlice> *pages, int *outIndex) const
{
    if (pages == 0 || outIndex == 0) {
        return false;
    }
    pages->clear();
    *outIndex = 0;
    const LineIndex idx(blocks, config);
    if (idx.size() == 0) {
        return true;
    }
    int before = 0;
    chainPages(idx, idx.find(blockId, codepointOffset), pages, &before);
    *outIndex = before;
    return true;
}

bool Paginator::buildPagesEndingBefore(const std::vector<LayoutBlock> &blocks,
                                       const LayoutConfig &config, unsigned long blockId,
                                       unsigned long codepointOffset,
                                       std::vector<PageSlice> *pages, int *outIndex) const
{
    if (pages == 0 || outIndex == 0) {
        return false;
    }
    pages->clear();
    *outIndex = 0;
    const LineIndex idx(blocks, config);
    if (idx.size() == 0) {
        return true;
    }
    const std::size_t at = idx.find(blockId, codepointOffset);
    int before = 0;
    chainPages(idx, at, pages, &before);
    // `before` pages precede the one that starts at the position; the last of them is the answer.
    *outIndex = before > 0 ? before - 1 : 0;
    return true;
}

bool Paginator::buildPagesFromEnd(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                                  std::vector<PageSlice> *pages) const
{
    if (pages == 0) {
        return false;
    }
    pages->clear();
    const LineIndex idx(blocks, config);
    int before = 0;
    chainPages(idx, idx.size(), pages, &before);
    return true;
}

} // namespace core
} // namespace berryreader

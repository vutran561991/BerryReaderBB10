#include "glyphatlas.h"

namespace berryreader {
namespace core {

ShelfGlyphAtlas::ShelfGlyphAtlas(int width, int height, int padding)
    : m_width(width > 0 ? width : 0)
    , m_height(height > 0 ? height : 0)
    , m_padding(padding > 0 ? padding : 0)
    , m_nextShelfY(0)
    , m_usedArea(0)
{
}

bool ShelfGlyphAtlas::find(const GlyphKey &key, AtlasRegion *region) const
{
    std::map<GlyphKey, AtlasRegion>::const_iterator it = m_regions.find(key);
    if (it == m_regions.end()) {
        return false;
    }
    *region = it->second;
    return true;
}

bool ShelfGlyphAtlas::insert(const GlyphKey &key, int width, int height, AtlasRegion *region)
{
    if (find(key, region)) {
        return true;
    }
    if (width <= 0 || height <= 0) {
        return false;
    }
    // Compared before adding the padding, so a hostile size near INT_MAX cannot overflow.
    if (width > m_width - m_padding || height > m_height - m_padding) {
        return false;
    }
    const int cellWidth = width + m_padding;
    const int cellHeight = height + m_padding;
    // First shelf tall enough with room left; a glyph much smaller than the shelf still goes
    // there, which wastes some height but keeps the packer simple and its cost linear.
    Shelf *target = 0;
    for (std::size_t i = 0; i < m_shelves.size(); ++i) {
        Shelf &shelf = m_shelves[i];
        if (cellHeight <= shelf.height && cellWidth <= m_width - shelf.nextX) {
            target = &shelf;
            break;
        }
    }
    if (!target) {
        if (cellHeight > m_height - m_nextShelfY) {
            return false;
        }
        Shelf shelf;
        shelf.y = m_nextShelfY;
        shelf.height = cellHeight;
        shelf.nextX = 0;
        m_shelves.push_back(shelf);
        m_nextShelfY += shelf.height;
        target = &m_shelves.back();
    }
    const AtlasRegion placed(target->nextX, target->y, width, height);
    target->nextX += cellWidth;
    m_usedArea += static_cast<long>(cellWidth) * cellHeight;
    m_regions[key] = placed;
    *region = placed;
    return true;
}

void ShelfGlyphAtlas::clear()
{
    m_shelves.clear();
    m_regions.clear();
    m_nextShelfY = 0;
    m_usedArea = 0;
}

} // namespace core
} // namespace berryreader

#ifndef BERRYREADER_CORE_GLYPHATLAS_H
#define BERRYREADER_CORE_GLYPHATLAS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <map>
#include <vector>

#include "textshaping.h"

namespace berryreader {
namespace core {

/**
 * Shelf packer for a fixed-size glyph atlas texture: glyphs are placed left
 * to right on horizontal shelves; a new shelf opens below the last one when no shelf has
 * room. Only the bookkeeping lives here; the GPU surface owns the texture pixels.
 *
 * Bounded by construction: everything placed must fit in width x height, so the number of
 * entries can never exceed the atlas area. When the atlas is full the caller clears it and
 * rasterises the glyphs of the current frame again (no eviction of single glyphs).
 */
class ShelfGlyphAtlas : public IGlyphAtlas
{
public:
    /**
     * @param width atlas width in pixels (values below 1 make an atlas that holds nothing)
     * @param height atlas height in pixels
     * @param padding empty pixels kept right of and below each glyph (texture filtering)
     */
    ShelfGlyphAtlas(int width, int height, int padding);

    bool find(const GlyphKey &key, AtlasRegion *region) const;
    bool insert(const GlyphKey &key, int width, int height, AtlasRegion *region);
    void clear();

    /** Number of glyphs placed. */
    std::size_t size() const { return m_regions.size(); }
    /** Pixels covered by placed glyphs and their padding, for diagnostics. */
    long usedArea() const { return m_usedArea; }
    int width() const { return m_width; }
    int height() const { return m_height; }

private:
    struct Shelf {
        int y;
        int height;
        int nextX;
    };

    int m_width;
    int m_height;
    int m_padding;
    int m_nextShelfY;
    long m_usedArea;
    std::vector<Shelf> m_shelves;
    std::map<GlyphKey, AtlasRegion> m_regions;
};

} // namespace core
} // namespace berryreader

#endif

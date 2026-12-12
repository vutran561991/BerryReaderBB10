#ifndef BERRYREADER_CORE_PIXELCANVAS_H
#define BERRYREADER_CORE_PIXELCANVAS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include "textshaping.h"

namespace berryreader {
namespace core {

/**
 * Drawing on a caller-owned 32-bit pixel buffer in the byte order R, G, B, A with
 * premultiplied colour, the layout of bb::PixelFormat::RGBA_Premultiplied (CPU surface) and
 * of a GL_RGBA texture upload (GPU surface). The frame both surfaces present.
 *
 * Every operation is clipped to the buffer, so a glyph or rectangle partly or entirely off
 * the page is safe. Blending is source-over in premultiplied space. The canvas never owns or
 * reallocates the pixels; it is not thread-safe (one owner thread per frame).
 */
class PixelCanvas
{
public:
    /** An invalid canvas (no pixels); every operation does nothing. */
    PixelCanvas();

    /**
     * @param pixels first byte of the top row
     * @param width width in pixels
     * @param height height in pixels
     * @param bytesPerLine row stride in bytes (at least 4 * width)
     */
    PixelCanvas(unsigned char *pixels, int width, int height, int bytesPerLine);

    /** True when the buffer and its geometry are usable. */
    bool isValid() const;
    int width() const { return m_width; }
    int height() const { return m_height; }

    /** Sets every pixel to `color` (straight alpha; stored premultiplied). */
    void clear(const RenderColor &color);

    /** Blends `color` over the rectangle (clipped). */
    void fillRect(int x, int y, int width, int height, const RenderColor &color);

    /**
     * Blends `color` over the buffer through an 8-bit coverage mask (a FreeType glyph bitmap
     * with FT_PIXEL_MODE_GRAY): coverage 0 leaves the pixel, 255 draws the full colour.
     * @param x left of the mask on the canvas (may be negative)
     * @param y top of the mask on the canvas (may be negative)
     * @param mask first byte of the top mask row
     * @param maskWidth mask width in pixels
     * @param maskHeight mask height in rows
     * @param maskStride bytes per mask row (at least maskWidth)
     */
    void blendMask(int x, int y, const unsigned char *mask, int maskWidth, int maskHeight,
                   int maskStride, const RenderColor &color);

    /** Copies tightly packed premultiplied RGBA pixels into the canvas row by row (clipped). */
    void copyPremultipliedRgba(const unsigned char *src, int width, int height, int srcStride);

    /** The stored (premultiplied) value of one pixel; black transparent when out of range. */
    RenderColor pixelAt(int x, int y) const;

private:
    struct Span {
        int left;
        int top;
        int right;   ///< Exclusive.
        int bottom;  ///< Exclusive.
    };

    /** Clips the rectangle to the canvas; false when nothing is left. */
    bool clip(int x, int y, int width, int height, Span *span) const;
    void blendPixel(unsigned char *pixel, const RenderColor &premultiplied, unsigned int coverage);

    unsigned char *m_pixels;
    int m_width;
    int m_height;
    int m_stride;
};

} // namespace core
} // namespace berryreader

#endif

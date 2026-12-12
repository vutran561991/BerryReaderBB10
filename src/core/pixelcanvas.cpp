#include "pixelcanvas.h"

#include <cstring>

namespace berryreader {
namespace core {

namespace {

/**
 * Clips [pos, pos + length) to [0, limit) without forming a sum that could overflow int
 * (hostile glyph metrics can be near INT_MAX or INT_MIN; long is 32 bits on both compilers).
 */
bool clipAxis(int pos, int length, int limit, int *low, int *high)
{
    if (length <= 0 || limit <= 0 || pos >= limit) {
        return false;
    }
    if (pos < 0) {
        const int end = pos + length;   // pos < 0 < length: cannot overflow
        if (end <= 0) {
            return false;
        }
        *low = 0;
        *high = end < limit ? end : limit;
    } else {
        *low = pos;
        *high = length > limit - pos ? limit : pos + length;
    }
    return true;
}

/** x * y / 255 rounded, for 8-bit values. */
unsigned int multiply255(unsigned int x, unsigned int y)
{
    const unsigned int t = x * y + 128;
    return (t + (t >> 8)) >> 8;
}

} // namespace

PixelCanvas::PixelCanvas()
    : m_pixels(0)
    , m_width(0)
    , m_height(0)
    , m_stride(0)
{
}

PixelCanvas::PixelCanvas(unsigned char *pixels, int width, int height, int bytesPerLine)
    : m_pixels(pixels)
    , m_width(width)
    , m_height(height)
    , m_stride(bytesPerLine)
{
}

bool PixelCanvas::isValid() const
{
    return m_pixels != 0 && m_width > 0 && m_height > 0 && m_stride > 0 &&
           m_stride / 4 >= m_width;
}

void PixelCanvas::clear(const RenderColor &color)
{
    if (!isValid()) {
        return;
    }
    const RenderColor p = color.premultiplied();
    for (int row = 0; row < m_height; ++row) {
        unsigned char *pixel = m_pixels + static_cast<long>(row) * m_stride;
        for (int column = 0; column < m_width; ++column, pixel += 4) {
            pixel[0] = p.red;
            pixel[1] = p.green;
            pixel[2] = p.blue;
            pixel[3] = p.alpha;
        }
    }
}

void PixelCanvas::fillRect(int x, int y, int width, int height, const RenderColor &color)
{
    Span span;
    if (!isValid() || color.alpha == 0 || !clip(x, y, width, height, &span)) {
        return;
    }
    const RenderColor p = color.premultiplied();
    for (int row = span.top; row < span.bottom; ++row) {
        unsigned char *pixel = m_pixels + static_cast<long>(row) * m_stride + span.left * 4;
        for (int column = span.left; column < span.right; ++column, pixel += 4) {
            blendPixel(pixel, p, 255);
        }
    }
}

void PixelCanvas::blendMask(int x, int y, const unsigned char *mask, int maskWidth,
                            int maskHeight, int maskStride, const RenderColor &color)
{
    Span span;
    if (!isValid() || mask == 0 || maskStride < maskWidth || color.alpha == 0 ||
        !clip(x, y, maskWidth, maskHeight, &span)) {
        return;
    }
    const RenderColor p = color.premultiplied();
    for (int row = span.top; row < span.bottom; ++row) {
        const unsigned char *coverage =
            mask + static_cast<long>(row - y) * maskStride + (span.left - x);
        unsigned char *pixel = m_pixels + static_cast<long>(row) * m_stride + span.left * 4;
        for (int column = span.left; column < span.right; ++column, pixel += 4, ++coverage) {
            if (*coverage != 0) {
                blendPixel(pixel, p, *coverage);
            }
        }
    }
}

void PixelCanvas::copyPremultipliedRgba(const unsigned char *src, int width, int height,
                                        int srcStride)
{
    Span span;
    if (!isValid() || src == 0 || srcStride < width * 4 || !clip(0, 0, width, height, &span)) {
        return;
    }
    const std::size_t rowBytes = static_cast<std::size_t>(span.right - span.left) * 4U;
    for (int row = span.top; row < span.bottom; ++row) {
        const unsigned char *in = src + static_cast<long>(row) * srcStride + span.left * 4;
        unsigned char *out = m_pixels + static_cast<long>(row) * m_stride + span.left * 4;
        std::memcpy(out, in, rowBytes);
    }
}

RenderColor PixelCanvas::pixelAt(int x, int y) const
{
    if (!isValid() || x < 0 || y < 0 || x >= m_width || y >= m_height) {
        return RenderColor(0, 0, 0, 0);
    }
    const unsigned char *pixel = m_pixels + static_cast<long>(y) * m_stride + x * 4;
    return RenderColor(pixel[0], pixel[1], pixel[2], pixel[3]);
}

bool PixelCanvas::clip(int x, int y, int width, int height, Span *span) const
{
    return clipAxis(x, width, m_width, &span->left, &span->right) &&
           clipAxis(y, height, m_height, &span->top, &span->bottom);
}

void PixelCanvas::blendPixel(unsigned char *pixel, const RenderColor &p, unsigned int coverage)
{
    // Source scaled by coverage, then source-over: dst = src + dst * (1 - srcAlpha).
    const unsigned int sr = multiply255(p.red, coverage);
    const unsigned int sg = multiply255(p.green, coverage);
    const unsigned int sb = multiply255(p.blue, coverage);
    const unsigned int sa = multiply255(p.alpha, coverage);
    const unsigned int inverse = 255 - sa;
    pixel[0] = static_cast<unsigned char>(sr + multiply255(pixel[0], inverse));
    pixel[1] = static_cast<unsigned char>(sg + multiply255(pixel[1], inverse));
    pixel[2] = static_cast<unsigned char>(sb + multiply255(pixel[2], inverse));
    pixel[3] = static_cast<unsigned char>(sa + multiply255(pixel[3], inverse));
}

} // namespace core
} // namespace berryreader

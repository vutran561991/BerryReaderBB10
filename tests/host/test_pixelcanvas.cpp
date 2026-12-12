#include "doctest.h"

#include <climits>
#include <vector>

#include "core/pixelcanvas.h"

using namespace berryreader::core;

namespace {

struct Buffer {
    std::vector<unsigned char> bytes;
    PixelCanvas canvas;

    Buffer(int width, int height, int padding = 0)
        : bytes(static_cast<std::size_t>((width * 4 + padding) * height), 0x5A)
        , canvas(&bytes[0], width, height, width * 4 + padding) {}
};

} // namespace

TEST_CASE("invalid canvases do nothing")
{
    PixelCanvas none;
    CHECK_FALSE(none.isValid());
    none.clear(RenderColor(1, 2, 3));
    none.fillRect(0, 0, 1, 1, RenderColor());
    none.blendMask(0, 0, 0, 1, 1, 1, RenderColor());
    CHECK(none.pixelAt(0, 0) == RenderColor(0, 0, 0, 0));

    unsigned char pixel[4] = { 0, 0, 0, 0 };
    CHECK_FALSE(PixelCanvas(pixel, 1, 1, 3).isValid());   // stride shorter than a row
    CHECK_FALSE(PixelCanvas(pixel, 0, 1, 4).isValid());
    CHECK_FALSE(PixelCanvas(pixel, 1, -1, 4).isValid());
    CHECK(PixelCanvas(pixel, 1, 1, 4).isValid());
}

TEST_CASE("clear stores the premultiplied colour, respecting the stride")
{
    Buffer b(3, 2, 4);
    b.canvas.clear(RenderColor(200, 100, 50, 128));
    CHECK(b.canvas.width() == 3);
    CHECK(b.canvas.height() == 2);
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(100, 50, 25, 128));
    CHECK(b.canvas.pixelAt(2, 1) == RenderColor(100, 50, 25, 128));
    // Row padding untouched.
    CHECK(b.bytes[12] == 0x5A);
    CHECK(b.bytes[15] == 0x5A);
    CHECK(b.canvas.pixelAt(3, 0) == RenderColor(0, 0, 0, 0));
    CHECK(b.canvas.pixelAt(-1, 0) == RenderColor(0, 0, 0, 0));
    CHECK(b.canvas.pixelAt(0, 2) == RenderColor(0, 0, 0, 0));
}

TEST_CASE("fillRect blends source-over and clips to the canvas")
{
    Buffer b(4, 4);
    b.canvas.clear(RenderColor(255, 255, 255));
    b.canvas.fillRect(-2, -2, 4, 4, RenderColor(0, 0, 0));
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(0, 0, 0, 255));
    CHECK(b.canvas.pixelAt(1, 1) == RenderColor(0, 0, 0, 255));
    CHECK(b.canvas.pixelAt(2, 2) == RenderColor(255, 255, 255, 255));
    b.canvas.fillRect(2, 2, 10, 10, RenderColor(0, 0, 255, 128));
    CHECK(b.canvas.pixelAt(3, 3) == RenderColor(127, 127, 255, 255));
    // Nothing left after clipping, empty sizes, transparent colour, huge sizes.
    b.canvas.fillRect(10, 10, 2, 2, RenderColor(1, 1, 1));
    b.canvas.fillRect(0, 0, 0, 2, RenderColor(1, 1, 1));
    b.canvas.fillRect(0, 0, 2, 2, RenderColor(1, 1, 1, 0));
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(0, 0, 0, 255));
    b.canvas.fillRect(INT_MAX - 1, 0, INT_MAX, 1, RenderColor(1, 1, 1));
    b.canvas.fillRect(3, 0, INT_MAX, 1, RenderColor(9, 9, 9));
    CHECK(b.canvas.pixelAt(3, 0) == RenderColor(9, 9, 9, 255));
}

TEST_CASE("blendMask draws coverage, clips negative positions and ignores bad masks")
{
    Buffer b(3, 2);
    b.canvas.clear(RenderColor(255, 255, 255));
    // 2x2 mask with a stride of 3; coverage 255, 0 / 128, 255.
    const unsigned char mask[] = { 255, 0, 77, 128, 255, 77 };
    b.canvas.blendMask(1, 0, mask, 2, 2, 3, RenderColor(0, 0, 0));
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(255, 255, 255, 255));
    CHECK(b.canvas.pixelAt(1, 0) == RenderColor(0, 0, 0, 255));
    CHECK(b.canvas.pixelAt(2, 0) == RenderColor(255, 255, 255, 255));
    CHECK(b.canvas.pixelAt(1, 1) == RenderColor(127, 127, 127, 255));
    CHECK(b.canvas.pixelAt(2, 1) == RenderColor(0, 0, 0, 255));

    Buffer c(2, 2);
    c.canvas.clear(RenderColor(0, 0, 0, 0));
    c.canvas.blendMask(-1, -1, mask, 2, 2, 3, RenderColor(255, 0, 0));
    CHECK(c.canvas.pixelAt(0, 0) == RenderColor(255, 0, 0, 255));
    CHECK(c.canvas.pixelAt(1, 1) == RenderColor(0, 0, 0, 0));

    Buffer d(2, 2);
    d.canvas.clear(RenderColor(0, 0, 0, 0));
    d.canvas.blendMask(0, 0, 0, 2, 2, 2, RenderColor(255, 0, 0));
    d.canvas.blendMask(0, 0, mask, 2, 2, 1, RenderColor(255, 0, 0));   // stride < width
    d.canvas.blendMask(0, 0, mask, 2, 2, 3, RenderColor(255, 0, 0, 0));
    d.canvas.blendMask(5, 5, mask, 2, 2, 3, RenderColor(255, 0, 0));
    CHECK(d.canvas.pixelAt(0, 0) == RenderColor(0, 0, 0, 0));
}

TEST_CASE("copyPremultipliedRgba copies valid buffers and clips oversized inputs")
{
    Buffer b(2, 2, 4);
    b.canvas.clear(RenderColor(0, 0, 0, 255));
    const unsigned char src[] = {
        10, 20, 30, 255,  40, 50, 60, 255,  99, 99, 99, 255,
        70, 80, 90, 255,  11, 22, 33, 255,  99, 99, 99, 255,
        12, 13, 14, 255,  15, 16, 17, 255,  99, 99, 99, 255
    };
    b.canvas.copyPremultipliedRgba(src, 3, 3, 12);
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(10, 20, 30, 255));
    CHECK(b.canvas.pixelAt(1, 0) == RenderColor(40, 50, 60, 255));
    CHECK(b.canvas.pixelAt(0, 1) == RenderColor(70, 80, 90, 255));
    CHECK(b.canvas.pixelAt(1, 1) == RenderColor(11, 22, 33, 255));
    // Padding untouched.
    CHECK(b.bytes[8] == 0x5A);

    // Invalid inputs do not overwrite buffer.
    b.canvas.copyPremultipliedRgba(0, 2, 2, 8);
    b.canvas.copyPremultipliedRgba(src, 2, 2, 4); // stride < width * 4
    b.canvas.copyPremultipliedRgba(src, 0, 2, 8);
    CHECK(b.canvas.pixelAt(0, 0) == RenderColor(10, 20, 30, 255));
}

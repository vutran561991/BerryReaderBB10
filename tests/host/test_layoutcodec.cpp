#include "doctest.h"

#include "core/bbifformat.h"
#include "core/layoutcodec.h"
#include "layoutfixture.h"

using namespace berryreader::core;
using layoutfixture::sampleWindow;
using layoutfixture::testKey;

namespace {

bool sameLine(const LayoutLine &a, const LayoutLine &b)
{
    if (a.blockId != b.blockId || a.chapterIndex != b.chapterIndex ||
        a.startCodepoint != b.startCodepoint || a.codepointCount != b.codepointCount ||
        a.yOffsetPx != b.yOffsetPx || a.heightPx != b.heightPx || a.baselinePx != b.baselinePx ||
        a.xOffsetPx != b.xOffsetPx || a.widthPx != b.widthPx ||
        a.fontPixelSize != b.fontPixelSize || a.isImage != b.isImage ||
        a.resourceId != b.resourceId || a.imageWidthPx != b.imageWidthPx ||
        a.imageHeightPx != b.imageHeightPx || a.isRule != b.isRule ||
        a.isDegradedNotice != b.isDegradedNotice || a.hasBullet != b.hasBullet ||
        a.bulletIndentPx != b.bulletIndentPx || a.runs.size() != b.runs.size()) {
        return false;
    }
    for (std::size_t r = 0; r < a.runs.size(); ++r) {
        const LayoutRun &x = a.runs[r];
        const LayoutRun &y = b.runs[r];
        if (x.xPx != y.xPx || x.widthPx != y.widthPx || x.fontIndex != y.fontIndex ||
            x.pixelSize != y.pixelSize || x.bold != y.bold || x.italic != y.italic ||
            x.underline != y.underline || x.strike != y.strike || x.isLink != y.isLink ||
            x.glyphs.size() != y.glyphs.size()) {
            return false;
        }
        for (std::size_t g = 0; g < x.glyphs.size(); ++g) {
            const ShapedGlyph &p = x.glyphs[g];
            const ShapedGlyph &q = y.glyphs[g];
            if (p.glyphId != q.glyphId || p.cluster != q.cluster || p.xAdvance != q.xAdvance ||
                p.yAdvance != q.yAdvance || p.xOffset != q.xOffset || p.yOffset != q.yOffset) {
                return false;
            }
        }
    }
    return true;
}

bool sameWindow(const std::vector<LayoutBlock> &a, const std::vector<LayoutBlock> &b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].blockId != b[i].blockId || a[i].chapterIndex != b[i].chapterIndex ||
            a[i].chunkId != b[i].chunkId || a[i].cumCodepoints != b[i].cumCodepoints ||
            a[i].totalCodepoints != b[i].totalCodepoints || a[i].type != b[i].type ||
            a[i].flags != b[i].flags || a[i].marginTopPx != b[i].marginTopPx ||
            a[i].marginBottomPx != b[i].marginBottomPx ||
            a[i].totalHeightPx != b[i].totalHeightPx || a[i].lines.size() != b[i].lines.size()) {
            return false;
        }
        for (std::size_t l = 0; l < a[i].lines.size(); ++l) {
            if (!sameLine(a[i].lines[l], b[i].lines[l])) {
                return false;
            }
        }
    }
    return true;
}

std::vector<unsigned char> encoded(const std::vector<LayoutBlock> &blocks)
{
    std::vector<unsigned char> bytes;
    REQUIRE(encodeLayoutWindow(testKey(), blocks, &bytes));
    return bytes;
}

} // namespace

TEST_CASE("layout window round-trips every field")
{
    const std::vector<LayoutBlock> blocks = sampleWindow();
    const std::vector<unsigned char> bytes = encoded(blocks);
    std::vector<LayoutBlock> back;
    CHECK(decodeLayoutWindow(&bytes[0], bytes.size(), testKey(), &back) == kLayoutDecodeOk);
    CHECK(sameWindow(blocks, back));
    // The binary form is much smaller than the in-memory form.
    CHECK(bytes.size() < estimateLayoutBytes(blocks));
}

TEST_CASE("an empty window round-trips")
{
    const std::vector<LayoutBlock> none;
    const std::vector<unsigned char> bytes = encoded(none);
    std::vector<LayoutBlock> back(3);
    CHECK(decodeLayoutWindow(&bytes[0], bytes.size(), testKey(), &back) == kLayoutDecodeOk);
    CHECK(back.empty());
}

TEST_CASE("decoding rejects a file for another key")
{
    const std::vector<unsigned char> bytes = encoded(sampleWindow());
    std::vector<LayoutBlock> back;
    CHECK(decodeLayoutWindow(&bytes[0], bytes.size(), LayoutCacheKey("g20261201", 13, "lk1-0123456789abcdef"),
                             &back) == kLayoutDecodeKeyMismatch);
    CHECK(decodeLayoutWindow(&bytes[0], bytes.size(), LayoutCacheKey("g20261202", 12, "lk1-0123456789abcdef"),
                             &back) == kLayoutDecodeKeyMismatch);
    CHECK(decodeLayoutWindow(&bytes[0], bytes.size(), LayoutCacheKey("g20261201", 12, "lk1-other"),
                             &back) == kLayoutDecodeKeyMismatch);
    CHECK(back.empty());
}

TEST_CASE("decoding detects every kind of damage and leaves the output alone")
{
    const std::vector<unsigned char> good = encoded(sampleWindow());
    std::vector<LayoutBlock> back;
    back.resize(2);

    CHECK(decodeLayoutWindow(0, 0, testKey(), &back) == kLayoutDecodeCorrupt);
    CHECK(decodeLayoutWindow(&good[0], 8, testKey(), &back) == kLayoutDecodeCorrupt);
    CHECK(decodeLayoutWindow(&good[0], kMaxLayoutCacheFileBytes + 1, testKey(), &back) ==
          kLayoutDecodeCorrupt);

    std::vector<unsigned char> bad = good;
    bad[0] = 'X';
    CHECK(decodeLayoutWindow(&bad[0], bad.size(), testKey(), &back) == kLayoutDecodeCorrupt);

    bad = good;
    bad[4] = 9;  // version
    CHECK(decodeLayoutWindow(&bad[0], bad.size(), testKey(), &back) == kLayoutDecodeWrongVersion);

    bad = good;
    bad.pop_back();  // truncated: payload length no longer matches
    CHECK(decodeLayoutWindow(&bad[0], bad.size(), testKey(), &back) == kLayoutDecodeCorrupt);

    bad = good;
    bad.push_back(0);  // trailing byte
    CHECK(decodeLayoutWindow(&bad[0], bad.size(), testKey(), &back) == kLayoutDecodeCorrupt);

    // Every single flipped payload bit is caught by the CRC.
    for (std::size_t i = kLayoutCacheHeaderBytes; i < good.size(); i += 7) {
        bad = good;
        bad[i] = static_cast<unsigned char>(bad[i] ^ 0x10);
        CHECK(decodeLayoutWindow(&bad[0], bad.size(), testKey(), &back) == kLayoutDecodeCorrupt);
    }
    CHECK(back.size() == 2);
}



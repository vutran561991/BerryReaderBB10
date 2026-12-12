#include "doctest.h"

#include "core/bbifformat.h"
#include "core/layoutcodec.h"
#include "layoutfixture.h"

using namespace berryreader::core;
using layoutfixture::sampleWindow;
using layoutfixture::testKey;

namespace {

typedef std::vector<unsigned char> Bytes;

void var(Bytes *o, unsigned long long v)
{
    while (v >= 0x80ULL) {
        o->push_back(static_cast<unsigned char>((v & 0x7FULL) | 0x80ULL));
        v >>= 7;
    }
    o->push_back(static_cast<unsigned char>(v));
}

void sgn(Bytes *o, long long v)
{
    var(o, (static_cast<unsigned long long>(v) << 1) ^ (v < 0 ? ~0ULL : 0ULL));
}

void str(Bytes *o, const std::string &s)
{
    var(o, s.size());
    o->insert(o->end(), s.begin(), s.end());
}

/** Payload start: the test key. */
Bytes keyPayload()
{
    Bytes p;
    str(&p, "g20261201");
    var(&p, 12);
    str(&p, "lk1-0123456789abcdef");
    return p;
}

/** Wraps a hand-made payload in a header with a correct length and CRC32. */
Bytes wrap(const Bytes &payload)
{
    Bytes out(kLayoutCacheHeaderBytes, 0);
    out[0] = 'B'; out[1] = 'L'; out[2] = 'C'; out[3] = '1';
    bbifWriteU32(&out[4], kLayoutCacheFormatVersion);
    bbifWriteU32(&out[8], static_cast<unsigned long>(payload.size()));
    bbifWriteU32(&out[12], bbifCrc32(&payload[0], payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

LayoutDecodeStatus decodeWrapped(const Bytes &payload)
{
    const Bytes file = wrap(payload);
    std::vector<LayoutBlock> out;
    const LayoutDecodeStatus status = decodeLayoutWindow(&file[0], file.size(), testKey(), &out);
    CHECK((status == kLayoutDecodeOk) == !out.empty());
    return status;
}

/** One block header (without its lines) with a given line count. */
void blockHeader(Bytes *p, unsigned long type, unsigned long long lineCount)
{
    var(p, 1);     // blockId
    var(p, 0);     // chapterIndex
    var(p, 0);     // chunkId
    var(p, 0);     // cumCodepoints
    var(p, 5);     // totalCodepoints
    var(p, type);
    var(p, 0);     // flags
    sgn(p, 0);
    sgn(p, 0);
    sgn(p, 10);
    var(p, lineCount);
}

/** One line with `runCount` runs, every other field zero. */
void lineWithRuns(Bytes *p, unsigned long long runCount)
{
    for (int i = 0; i < 4; ++i) var(p, 0);   // blockId..codepointCount
    for (int i = 0; i < 6; ++i) sgn(p, 0);   // y, height, baseline, x, width, font px
    p->push_back(0);                          // flags
    var(p, 0xFFFFFFFFULL);                    // resourceId
    for (int i = 0; i < 3; ++i) sgn(p, 0);    // image w/h, bullet indent
    var(p, runCount);
}

/** One run header with `glyphCount` glyphs. */
void runWithGlyphs(Bytes *p, unsigned long long glyphCount)
{
    for (int i = 0; i < 4; ++i) sgn(p, 0);
    p->push_back(0);
    var(p, glyphCount);
}

void glyph(Bytes *p, long long clusterDelta, long long xAdvance)
{
    var(p, 5);
    sgn(p, clusterDelta);
    sgn(p, xAdvance);
    sgn(p, 0);
    sgn(p, 0);
    sgn(p, 0);
}

} // namespace

TEST_CASE("hand-made payload with the same structure decodes")
{
    Bytes p = keyPayload();
    var(&p, 1);
    blockHeader(&p, kBbifBlockParagraph, 1);
    lineWithRuns(&p, 1);
    runWithGlyphs(&p, 2);
    glyph(&p, 0, 600);
    glyph(&p, 3, 600);
    CHECK(decodeWrapped(p) == kLayoutDecodeOk);
}

TEST_CASE("decoding refuses malformed payloads even when the CRC is right")
{
    {   // block count larger than the bytes that remain
        Bytes p = keyPayload();
        var(&p, 5000);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // block count above the cap
        Bytes p = keyPayload();
        var(&p, kMaxLayoutCacheBlocks + 1);
        p.resize(p.size() + 300000, 0);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // unknown block type
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, 99, 0);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // line count larger than the remaining bytes
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1000);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // run count larger than the remaining bytes
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1);
        lineWithRuns(&p, 4000);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // glyph count larger than the remaining bytes
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1);
        lineWithRuns(&p, 1);
        runWithGlyphs(&p, 90000);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // cluster delta that makes the cluster negative
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1);
        lineWithRuns(&p, 1);
        runWithGlyphs(&p, 1);
        glyph(&p, -4, 600);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // signed value outside the int range
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1);
        lineWithRuns(&p, 1);
        runWithGlyphs(&p, 1);
        glyph(&p, 0, 5000000000LL);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // unsigned value outside 32 bits (blockId)
        Bytes p = keyPayload();
        var(&p, 1);
        var(&p, 0x1FFFFFFFFULL);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // a varint that never ends
        Bytes p = keyPayload();
        var(&p, 1);
        p.insert(p.end(), 12, 0xFF);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // a 10-byte varint whose last byte overflows 64 bits
        Bytes p = keyPayload();
        var(&p, 1);
        p.insert(p.end(), 9, 0xFF);
        p.push_back(0x7F);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // key string longer than the allowed length
        Bytes p;
        var(&p, 5000);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // key string longer than the bytes that remain
        Bytes p;
        var(&p, 50);
        p.push_back('a');
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // payload cut off in the middle of a block
        Bytes p = keyPayload();
        var(&p, 1);
        var(&p, 1);
        var(&p, 0);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // bytes left over after the last block
        Bytes p = keyPayload();
        var(&p, 0);
        p.push_back(7);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
    }
    {   // truncated in the middle of a line, and a one-byte payload
        Bytes p = keyPayload();
        var(&p, 1);
        blockHeader(&p, kBbifBlockParagraph, 1);
        for (int i = 0; i < 4; ++i) var(&p, 0);
        for (int i = 0; i < 6; ++i) sgn(&p, 0);
        CHECK(decodeWrapped(p) == kLayoutDecodeCorrupt);
        CHECK(decodeWrapped(Bytes(1, 0)) == kLayoutDecodeCorrupt);
    }
}

TEST_CASE("encoding refuses windows it could not read back")
{
    std::vector<unsigned char> out;
    CHECK_FALSE(encodeLayoutWindow(LayoutCacheKey("../g", 1, "lk1"), sampleWindow(), &out));
    CHECK_FALSE(encodeLayoutWindow(LayoutCacheKey("g", 1, "a/b"), sampleWindow(), &out));
    CHECK_FALSE(encodeLayoutWindow(LayoutCacheKey("g", 1, std::string(200, 'a')), sampleWindow(), &out));

    const std::vector<LayoutBlock> tooMany(kMaxLayoutCacheBlocks + 1);
    CHECK_FALSE(encodeLayoutWindow(testKey(), tooMany, &out));

    std::vector<LayoutBlock> manyLines(1);
    manyLines[0].lines.resize(100001);
    CHECK_FALSE(encodeLayoutWindow(testKey(), manyLines, &out));

    std::vector<LayoutBlock> manyRuns(1);
    manyRuns[0].lines.resize(1);
    manyRuns[0].lines[0].runs.resize(100001);
    CHECK_FALSE(encodeLayoutWindow(testKey(), manyRuns, &out));

    std::vector<LayoutBlock> manyGlyphs(1);
    manyGlyphs[0].lines.resize(1);
    manyGlyphs[0].lines[0].runs.resize(1);
    manyGlyphs[0].lines[0].runs[0].glyphs.resize(400001);
    CHECK_FALSE(encodeLayoutWindow(testKey(), manyGlyphs, &out));

    // Within the element caps but too many bytes for one cache file.
    std::vector<LayoutBlock> big(1);
    big[0].lines.resize(1);
    big[0].lines[0].runs.resize(1);
    std::vector<ShapedGlyph> &glyphs = big[0].lines[0].runs[0].glyphs;
    glyphs.resize(300000);
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        glyphs[i].glyphId = 0xFFFFFFFFUL;
        glyphs[i].cluster = (i % 2) ? 0 : 0x3FFFFFFF;
        glyphs[i].xAdvance = 0x3FFFFFFF;
        glyphs[i].yAdvance = 0x3FFFFFFF;
        glyphs[i].xOffset = 0x3FFFFFFF;
        glyphs[i].yOffset = 0x3FFFFFFF;
    }
    CHECK_FALSE(encodeLayoutWindow(testKey(), big, &out));
}

TEST_CASE("estimated layout bytes grow with the content")
{
    CHECK(estimateLayoutBytes(std::vector<LayoutBlock>()) == 0);
    const std::vector<LayoutBlock> window = sampleWindow();
    CHECK(estimateLayoutBytes(window) >= window.size() * sizeof(LayoutBlock));
    std::vector<LayoutBlock> one(window.begin(), window.begin() + 1);
    CHECK(estimateLayoutBytes(window) > estimateLayoutBytes(one));
}

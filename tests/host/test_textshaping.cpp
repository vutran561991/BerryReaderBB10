#include "doctest.h"

#include <string>
#include <vector>

#include "core/textshaping.h"

using namespace berryreader::core;

namespace {

// "Việt" with a precomposed e-circumflex-dot-below (U+1EC7).
const std::string kVietPrecomposed = "Vi\xE1\xBB\x87t";
// "Việt" decomposed: e + U+0323 (dot below) + U+0302 (circumflex).
const std::string kVietDecomposed = "Vie\xCC\xA3\xCC\x82t";

std::vector<unsigned long> decodeAll(const std::string &text)
{
    std::vector<unsigned long> out;
    std::size_t pos = 0;
    unsigned long cp = 0;
    while (decodeUtf8(text, &pos, &cp)) {
        out.push_back(cp);
    }
    return out;
}

std::vector<std::size_t> order(const unsigned char *levels, std::size_t count)
{
    std::vector<unsigned char> in(levels, levels + count);
    std::vector<std::size_t> out;
    reorderVisual(in, &out);
    return out;
}

} // namespace

TEST_CASE("UTF-8 decoding: ASCII, two to four bytes")
{
    const std::vector<unsigned long> cps = decodeAll("a\xC3\xA9\xE1\xBB\x87\xF0\x9F\x98\x80");
    REQUIRE(cps.size() == 4);
    CHECK(cps[0] == 'a');
    CHECK(cps[1] == 0xE9);
    CHECK(cps[2] == 0x1EC7);
    CHECK(cps[3] == 0x1F600);
    std::size_t pos = 0;
    unsigned long cp = 0;
    CHECK_FALSE(decodeUtf8(std::string(), &pos, &cp));
}

TEST_CASE("UTF-8 decoding: invalid input gives U+FFFD and advances one byte")
{
    CHECK(decodeAll("\x80") == std::vector<unsigned long>(1, kReplacementCharacter));
    CHECK(decodeAll("\xC0\xAF").size() == 2);                         // overlong '/'
    CHECK(decodeAll("\xE0\x80\xAF").size() == 3);                     // overlong 3-byte
    CHECK(decodeAll("\xED\xA0\x80")[0] == kReplacementCharacter);     // surrogate D800
    CHECK(decodeAll("\xF4\x90\x80\x80")[0] == kReplacementCharacter); // above U+10FFFF
    CHECK(decodeAll("\xF5\x80").size() == 2);                         // lead byte never valid
    const std::vector<unsigned long> truncated = decodeAll("\xE1\xBB");
    REQUIRE(truncated.size() == 2);
    CHECK(truncated[0] == kReplacementCharacter);
    const std::vector<unsigned long> broken = decodeAll("\xE1" "a");
    REQUIRE(broken.size() == 2);
    CHECK(broken[1] == 'a');
}

TEST_CASE("UTF-8 encoding round trip and refusals")
{
    std::string out;
    appendUtf8(&out, 'A');
    appendUtf8(&out, 0xE9);
    appendUtf8(&out, 0x1EC7);
    appendUtf8(&out, 0x1F600);
    CHECK(out == "A\xC3\xA9\xE1\xBB\x87\xF0\x9F\x98\x80");
    std::string bad;
    appendUtf8(&bad, 0xD800);
    appendUtf8(&bad, 0x110000);
    CHECK(bad == "\xEF\xBF\xBD\xEF\xBF\xBD");
}

TEST_CASE("code point counts and offset conversions")
{
    CHECK(codepointCount("") == 0);
    CHECK(codepointCount(kVietPrecomposed) == 4);
    CHECK(codepointCount(kVietDecomposed) == 6);
    CHECK(byteOffsetForCodepoint(kVietPrecomposed, 0) == 0);
    CHECK(byteOffsetForCodepoint(kVietPrecomposed, 2) == 2);
    CHECK(byteOffsetForCodepoint(kVietPrecomposed, 3) == 5);
    CHECK(byteOffsetForCodepoint(kVietPrecomposed, 99) == kVietPrecomposed.size());
    CHECK(codepointIndexForByte(kVietPrecomposed, 5) == 3);
    CHECK(codepointIndexForByte(kVietPrecomposed, 3) == 3);   // inside a sequence: counted
    CHECK(codepointIndexForByte(kVietPrecomposed, 999) == 4);
}

TEST_CASE("UTF-16 conversion maps every unit back to its UTF-8 byte")
{
    std::vector<unsigned short> units;
    std::vector<std::size_t> map;
    utf8ToUtf16("a\xE1\xBB\x87\xF0\x9F\x98\x80", &units, &map);
    REQUIRE(units.size() == 4);
    CHECK(units[0] == 'a');
    CHECK(units[1] == 0x1EC7);
    CHECK(units[2] == 0xD83D);
    CHECK(units[3] == 0xDE00);
    REQUIRE(map.size() == 5);
    CHECK(map[0] == 0);
    CHECK(map[1] == 1);
    CHECK(map[2] == 4);
    CHECK(map[3] == 4);
    CHECK(map[4] == 8);
    utf8ToUtf16("", &units, 0);
    CHECK(units.empty());
}

TEST_CASE("cluster extenders")
{
    CHECK(isClusterExtender(0x0301));   // acute
    CHECK(isClusterExtender(0x0323));   // dot below
    CHECK(isClusterExtender(0x05B0));   // Hebrew sheva
    CHECK(isClusterExtender(0x064E));   // Arabic fatha
    CHECK(isClusterExtender(0x200D));   // ZWJ
    CHECK(isClusterExtender(0xFE0F));   // variation selector 16
    CHECK(isClusterExtender(0x1F3FB));  // skin tone
    CHECK_FALSE(isClusterExtender('a'));
    CHECK_FALSE(isClusterExtender(0x1EC7));
    CHECK_FALSE(isClusterExtender(0x10FFFF));
}

TEST_CASE("cluster boundaries keep Vietnamese stacked marks with their letter")
{
    // V i e U+0323 U+0302 t: bytes 0 1 2 3-4 5-6 7
    CHECK(isClusterBoundary(kVietDecomposed, 0));
    CHECK(isClusterBoundary(kVietDecomposed, 2));
    CHECK_FALSE(isClusterBoundary(kVietDecomposed, 3));   // dot below
    CHECK_FALSE(isClusterBoundary(kVietDecomposed, 4));   // inside the UTF-8 sequence
    CHECK_FALSE(isClusterBoundary(kVietDecomposed, 5));   // circumflex
    CHECK(isClusterBoundary(kVietDecomposed, 7));
    CHECK(isClusterBoundary(kVietDecomposed, 8));
    CHECK(nextClusterBoundary(kVietDecomposed, 2) == 7);
    CHECK(previousClusterBoundary(kVietDecomposed, 7) == 2);
    CHECK(clampToClusterBoundary(kVietDecomposed, 5) == 2);
    CHECK(clampToClusterBoundary(kVietDecomposed, 7) == 7);
    CHECK(clampToClusterBoundary(kVietDecomposed, 100) == kVietDecomposed.size());
    CHECK(nextClusterBoundary(kVietDecomposed, 7) == 8);
    CHECK(nextClusterBoundary(kVietDecomposed, 8) == 8);
    CHECK(previousClusterBoundary(kVietDecomposed, 0) == 0);
}

TEST_CASE("cluster boundaries: precomposed text, CR LF, ZWJ and stray bytes")
{
    CHECK_FALSE(isClusterBoundary(kVietPrecomposed, 3));
    CHECK(isClusterBoundary(kVietPrecomposed, 5));
    CHECK_FALSE(isClusterBoundary("a\r\nb", 2));
    CHECK(isClusterBoundary("a\r\nb", 3));
    CHECK(isClusterBoundary("a\n\rb", 2));
    // woman ZWJ laptop: nothing inside the sequence is a boundary.
    const std::string zwj = "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB";
    CHECK_FALSE(isClusterBoundary(zwj, 4));
    CHECK_FALSE(isClusterBoundary(zwj, 7));
    CHECK(nextClusterBoundary(zwj, 0) == zwj.size());
    // A stray continuation byte is its own (replacement) character and a boundary.
    CHECK(isClusterBoundary("a\x80" "b", 1));
    CHECK(isClusterBoundary("a\x80" "b", 2));
    // A truncated sequence before a letter: the letter still starts a cluster.
    CHECK(isClusterBoundary("\xE1\xBB" "a", 2));
}

TEST_CASE("visual reorder follows UAX #9 rule L2")
{
    const unsigned char ltr[] = { 0, 0, 0 };
    CHECK(order(ltr, 3) == std::vector<std::size_t>({ 0, 1, 2 }));
    const unsigned char rtl[] = { 1, 1, 1 };
    CHECK(order(rtl, 3) == std::vector<std::size_t>({ 2, 1, 0 }));
    // LTR paragraph with an RTL word in the middle.
    const unsigned char mixed[] = { 0, 1, 1, 0 };
    CHECK(order(mixed, 4) == std::vector<std::size_t>({ 0, 2, 1, 3 }));
    // RTL paragraph with embedded LTR number (level 2) - the number keeps its order.
    const unsigned char nested[] = { 1, 2, 2, 1 };
    CHECK(order(nested, 4) == std::vector<std::size_t>({ 3, 1, 2, 0 }));
    // Even levels only: no reversal.
    const unsigned char even[] = { 2, 4, 4 };
    CHECK(order(even, 3) == std::vector<std::size_t>({ 0, 1, 2 }));
    // Levels above the maximum are clamped (no crash, odd 127 -> 126 even).
    const unsigned char huge[] = { 200, 200 };
    CHECK(order(huge, 2).size() == 2);
    CHECK(order(0, 0).empty());
}

TEST_CASE("script tags, colours, runs and glyph keys")
{
    CHECK(scriptTag("Latn") == 0x4C61746EUL);
    CHECK(scriptTag("Arab") == 0x41726162UL);
    CHECK(scriptTag("Lat") == 0);
    CHECK(scriptTag("Latin") == 0);
    CHECK(scriptTag("La1n") == 0);
    CHECK(scriptTag(0) == 0);

    CHECK(RenderColor(200, 100, 50, 255).premultiplied() == RenderColor(200, 100, 50, 255));
    CHECK(RenderColor(200, 100, 50, 128).premultiplied() == RenderColor(100, 50, 25, 128));
    CHECK(RenderColor(255, 255, 255, 0).premultiplied() == RenderColor(0, 0, 0, 0));
    CHECK(RenderColor() != RenderColor(1, 0, 0));

    CHECK(ScriptRun(0, 3, 0, 0).direction() == kLeftToRight);
    CHECK(ScriptRun(0, 3, 0, 1).direction() == kRightToLeft);

    ShapedRun run;
    CHECK(run.totalAdvance() == 0);
    CHECK_FALSE(run.hasMissingGlyph());
    ShapedGlyph g;
    g.glyphId = 5;
    g.xAdvance = 640;
    run.glyphs.push_back(g);
    g.glyphId = 0;
    g.xAdvance = 320;
    run.glyphs.push_back(g);
    CHECK(run.totalAdvance() == 960);
    CHECK(run.hasMissingGlyph());

    CHECK(GlyphKey(0, 5, 16) < GlyphKey(1, 1, 1));
    CHECK(GlyphKey(0, 5, 16) < GlyphKey(0, 1, 17));
    CHECK(GlyphKey(0, 4, 16) < GlyphKey(0, 5, 16));
    CHECK_FALSE(GlyphKey(0, 5, 16) < GlyphKey(0, 5, 16));
    CHECK(GlyphKey(0, 5, 16) == GlyphKey(0, 5, 16));
    CHECK_FALSE(GlyphKey(0, 5, 16) == GlyphKey(0, 6, 16));

    CHECK(LineBreak(3, true).mandatory);
    CHECK(ShapeRequest().pixelSize == 0);
}

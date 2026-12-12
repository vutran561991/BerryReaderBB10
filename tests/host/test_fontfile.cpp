#include "doctest.h"

#include <string>
#include <vector>

#include "core/fontfile.h"
#include "fontfixture.h"

using namespace berryreader::core;

using namespace fontfixture;

TEST_CASE("the Vietnamese list has 183 code points, the U+1EA0 block included")
{
    CHECK(vietnameseCodePointCount() == 183);
    CHECK(vietnameseCodePointAt(0) == 0x41);
    CHECK(vietnameseCodePointAt(182) == 0x1EF9);
    CHECK(vietnameseCodePointAt(183) == 0);
    bool hasDStroke = false;
    bool hasHookAbove = false;
    for (std::size_t i = 0; i < vietnameseCodePointCount(); ++i) {
        hasDStroke = hasDStroke || vietnameseCodePointAt(i) == 0x111;
        hasHookAbove = hasHookAbove || vietnameseCodePointAt(i) == 0x309;
    }
    CHECK(hasDStroke);
    CHECK(hasHookAbove);
}

TEST_CASE("a valid TrueType font with full Vietnamese coverage passes")
{
    FontFileInfo info;
    REQUIRE(check(goodFont(), &info) == kFontOk);
    CHECK(info.outline == kOutlineTrueType);
    CHECK(info.tableCount == 8);
    CHECK(info.coversVietnamese);
    CHECK(info.missingVietnamese == 0);
    CHECK(check(goodFont(), 0) == kFontOk);  // info is optional
}

TEST_CASE("coverage counts the missing Vietnamese letters")
{
    std::vector<unsigned long> points = vietnamese();
    points.pop_back();                        // U+1EF9
    points.erase(points.begin());             // 'A'
    FontFileInfo info;
    const Bytes font = buildFont(0x00010000UL, trueTypeTables(cmapTable(format4(points), 3, 1)));
    REQUIRE(check(font, &info) == kFontOk);
    CHECK_FALSE(info.coversVietnamese);
    CHECK(info.missingVietnamese == 2);
}

TEST_CASE("format 12 subtables and the Unicode platform are read")
{
    FontFileInfo info;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format12(vietnamese()), 3, 10))),
                  &info) == kFontOk);
    CHECK(info.coversVietnamese);
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format4(vietnamese()), 0, 3))),
                  &info) == kFontOk);
    CHECK(info.coversVietnamese);
}

TEST_CASE("a CFF OpenType font needs a CFF table instead of glyf and loca")
{
    std::vector<Table> tables = trueTypeTables(cmapTable(format4(vietnamese()), 3, 1));
    CHECK(check(buildFont(tag("OTTO"), tables)) == kFontMissingTable);
    tables[1].tag = "CFF ";
    tables[5].tag = "post";
    FontFileInfo info;
    REQUIRE(check(buildFont(tag("OTTO"), tables), &info) == kFontOk);
    CHECK(info.outline == kOutlineCff);
    CHECK(check(buildFont(tag("true"), trueTypeTables(cmapTable(format4(vietnamese()), 3, 1)))) ==
          kFontOk);
}

TEST_CASE("size limits and the sfnt magic")
{
    CHECK(checkFontFile(0, 100, 0) == kFontTooSmall);
    CHECK(check(Bytes(11, 0)) == kFontTooSmall);
    Bytes huge(kMaxFontFileBytes + 1, 0);
    CHECK(check(huge) == kFontTooLarge);
    Bytes font = goodFont();
    set32(font, 0, tag("ttcf"));
    CHECK(check(font) == kFontCollection);
    set32(font, 0, tag("wOFF"));
    CHECK(check(font) == kFontWebFont);
    set32(font, 0, tag("wOF2"));
    CHECK(check(font) == kFontWebFont);
    set32(font, 0, tag("%PDF"));
    CHECK(check(font) == kFontBadMagic);
    set32(font, 0, 0);
    CHECK(check(font) == kFontBadMagic);
}

TEST_CASE("table directory bounds")
{
    Bytes font = goodFont();
    font[4] = 0;
    font[5] = 0;
    CHECK(check(font) == kFontBadDirectory);           // no table
    font[4] = 0;
    font[5] = 65;
    CHECK(check(font) == kFontBadDirectory);           // over kMaxFontTables
    const Bytes whole = goodFont();
    const Bytes cut(whole.begin(), whole.begin() + 12 + 16 * 3);
    CHECK(check(cut) == kFontBadDirectory);            // directory longer than the file
}

TEST_CASE("tables must stay inside the file, without integer overflow")
{
    Bytes font = goodFont();
    set32(font, 12 + 8, 0xFFFFFFF0UL);                 // offset of the first table
    CHECK(check(font) == kFontTableOutOfBounds);
    font = goodFont();
    set32(font, 12 + 12, 0xFFFFFFFFUL);                // length of the first table
    CHECK(check(font) == kFontTableOutOfBounds);
    font = goodFont();
    set32(font, 12 + 12, static_cast<unsigned long>(font.size()));
    CHECK(check(font) == kFontTableOutOfBounds);       // offset + length just past the end
    font = goodFont();
    font.resize(font.size() - 4);                      // last table cut short
    CHECK(check(font) == kFontTableOutOfBounds);
}

TEST_CASE("tags must be printable and unique; required tables must exist")
{
    Bytes font = goodFont();
    font[12] = 0x01;
    CHECK(check(font) == kFontBadTag);
    std::vector<Table> tables = trueTypeTables(cmapTable(format4(vietnamese()), 3, 1));
    tables[3].tag = "cmap";
    CHECK(check(buildFont(0x00010000UL, tables)) == kFontBadTag);
    const char *const required[] = { "cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "name" };
    for (unsigned i = 0; i < 8; ++i) {
        std::vector<Table> missing = trueTypeTables(cmapTable(format4(vietnamese()), 3, 1));
        missing[i].tag = "zzzz";
        CAPTURE(required[i]);
        CHECK(check(buildFont(0x00010000UL, missing)) == kFontMissingTable);
    }
}

TEST_CASE("the head table must be long enough and carry the magic number")
{
    std::vector<Table> tables = trueTypeTables(cmapTable(format4(vietnamese()), 3, 1));
    tables[2].data.resize(20);
    CHECK(check(buildFont(0x00010000UL, tables)) == kFontBadHead);
    tables[2].data = headTable();
    tables[2].data[12] = 0;
    CHECK(check(buildFont(0x00010000UL, tables)) == kFontBadHead);
}

TEST_CASE("error names are stable")
{
    CHECK(std::string(fontFileErrorName(kFontOk)) == "ok");
    CHECK(std::string(fontFileErrorName(kFontTooSmall)) == "too_small");
    CHECK(std::string(fontFileErrorName(kFontTooLarge)) == "too_large");
    CHECK(std::string(fontFileErrorName(kFontBadMagic)) == "bad_magic");
    CHECK(std::string(fontFileErrorName(kFontCollection)) == "collection");
    CHECK(std::string(fontFileErrorName(kFontWebFont)) == "web_font");
    CHECK(std::string(fontFileErrorName(kFontBadDirectory)) == "bad_directory");
    CHECK(std::string(fontFileErrorName(kFontTableOutOfBounds)) == "table_out_of_bounds");
    CHECK(std::string(fontFileErrorName(kFontBadTag)) == "bad_tag");
    CHECK(std::string(fontFileErrorName(kFontMissingTable)) == "missing_table");
    CHECK(std::string(fontFileErrorName(kFontBadHead)) == "bad_head");
    CHECK(std::string(fontFileErrorName(kFontBadCmap)) == "bad_cmap");
    CHECK(std::string(fontFileErrorName(static_cast<FontFileError>(99))) == "unknown");
}

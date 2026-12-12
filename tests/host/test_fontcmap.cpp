#include "doctest.h"

#include <vector>

#include "core/fontfile.h"
#include "fontfixture.h"

// The cmap part of core::checkFontFile: damaged subtables, bounds, and the lookup budget
// (a hostile cmap must not make the coverage check slow).

using namespace berryreader::core;
using namespace fontfixture;

namespace {

/** A cmap table with `records` Windows (3,10) encoding records that all point at `subtable`. */
Bytes sharedCmap(const Bytes &subtable, unsigned records)
{
    Bytes b;
    put16(b, 0);
    put16(b, records);
    for (unsigned i = 0; i < records; ++i) {
        put16(b, 3);
        put16(b, 10);
        put32(b, 4 + 8 * records);
    }
    b.insert(b.end(), subtable.begin(), subtable.end());
    return b;
}

/** A format 12 subtable of `groups` groups, each mapping only U+0000 (sorted, never past c). */
Bytes zeroGroups(unsigned long groups)
{
    Bytes b;
    put16(b, 12);
    put16(b, 0);
    put32(b, 16 + 12 * groups);
    put32(b, 0);
    put32(b, groups);
    for (unsigned long g = 0; g < groups; ++g) {
        put32(b, 0);
        put32(b, 0);
        put32(b, 1);
    }
    return b;
}

/** A cmap table with two Windows (3,10) records, each pointing at its own copy of `subtable`. */
Bytes twoCopiesCmap(const Bytes &subtable)
{
    Bytes b;
    put16(b, 0);
    put16(b, 2);
    put16(b, 3);
    put16(b, 10);
    put32(b, 4 + 8 * 2);
    put16(b, 3);
    put16(b, 10);
    put32(b, 4 + 8 * 2 + subtable.size());
    b.insert(b.end(), subtable.begin(), subtable.end());
    b.insert(b.end(), subtable.begin(), subtable.end());
    return b;
}

} // namespace

TEST_CASE("a subtable shared by two records is read once (dedupe), two copies are read twice")
{
    // 8,000 groups that all cover only U+0000: every Vietnamese code point scans the whole
    // subtable and finds nothing, so one subtable costs vietnameseCodePointCount() x 8,000 steps,
    // under the budget, and two cost twice that, over it.
    const unsigned long groups = 8000UL;
    const unsigned long once = static_cast<unsigned long>(vietnameseCodePointCount()) * groups;
    REQUIRE(once <= kMaxCmapLookupSteps);
    REQUIRE(2UL * once > kMaxCmapLookupSteps);

    FontFileInfo info;
    // Both records point at the same bytes: deduplicated, so within the budget.
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(sharedCmap(zeroGroups(groups), 2))), &info) ==
            kFontOk);
    CHECK(info.missingVietnamese == vietnameseCodePointCount());
    // The same subtable twice at two offsets is two subtables: the second scan passes the budget.
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(twoCopiesCmap(zeroGroups(groups))))) ==
          kFontBadCmap);
}

TEST_CASE("damaged cmap tables are refused")
{
    // No Unicode subtable (Macintosh Roman only).
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format4(vietnamese()), 1, 0)))) ==
          kFontBadCmap);
    // Unsupported subtable format.
    Bytes six = format4(vietnamese());
    six[1] = 6;
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(six, 3, 1)))) == kFontBadCmap);
    // Odd segment count, and segments that do not fit.
    Bytes odd = format4(vietnamese());
    odd[7] = static_cast<unsigned char>(odd[7] | 1);
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(odd, 3, 1)))) == kFontBadCmap);
    Bytes many = format4(vietnamese());
    many[6] = 0xFF;
    many[7] = 0xFE;
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(many, 3, 1)))) == kFontBadCmap);
    // Subtable offset past the cmap table, encoding records past the table, tiny cmap.
    Bytes far = cmapTable(format4(vietnamese()), 3, 1);
    set32(far, 8, 0x7FFFFFF0UL);
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(far))) == kFontBadCmap);
    Bytes records = cmapTable(format4(vietnamese()), 3, 1);
    records[2] = 0x7F;
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(records))) == kFontBadCmap);
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(Bytes(2, 0)))) == kFontBadCmap);
    Bytes none = cmapTable(format4(vietnamese()), 3, 1);
    none[2] = 0;
    none[3] = 0;
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(none))) == kFontBadCmap);
}

TEST_CASE("format 12 group counts are bounded before they are used")
{
    Bytes groups = format12(vietnamese());
    set32(groups, 12, 0x10000000UL);                    // far more groups than bytes
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(groups, 3, 10)))) == kFontBadCmap);
    Bytes length = format12(vietnamese());
    set32(length, 4, 8);                                // length shorter than the groups
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(length, 3, 10)))) == kFontBadCmap);
    Bytes cut = format12(vietnamese());
    cut.resize(10);
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(cut, 3, 10)))) == kFontBadCmap);
}

TEST_CASE("format 4 with idRangeOffset reads glyph ids inside the subtable only")
{
    // One segment 'A'..'A' with idRangeOffset pointing at a glyph id array after the arrays.
    Bytes b;
    put16(b, 4);
    put16(b, 0);          // length, filled below
    put16(b, 0);
    put16(b, 4);          // segCountX2: 'A' segment + end segment
    put16(b, 0);
    put16(b, 0);
    put16(b, 0);
    put16(b, 0x41);
    put16(b, 0xFFFF);
    put16(b, 0);
    put16(b, 0x41);
    put16(b, 0xFFFF);
    put16(b, 0);
    put16(b, 1);
    put16(b, 4);          // idRangeOffset of segment 0: two words ahead (skips segment 1's)
    put16(b, 0);
    put16(b, 7);          // glyph id array: 'A' -> glyph 7
    b[2] = 0;
    b[3] = static_cast<unsigned char>(b.size());
    FontFileInfo info;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(b, 3, 1))), &info) == kFontOk);
    CHECK(info.missingVietnamese == vietnameseCodePointCount() - 1);  // only 'A' is mapped

    // An idRangeOffset that points past the subtable maps nothing.
    b[b.size() - 6] = 0x7F;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(b, 3, 1))), &info) == kFontOk);
    CHECK(info.missingVietnamese == vietnameseCodePointCount());
}

TEST_CASE("64 encoding records pointing at the same large subtable are read once, within the budget")
{
    // 65,536 groups that all start at U+0000: no early stop is possible, so one scan per code
    // point is vietnameseCodePointCount() x 65,536 steps. Before the fix the 64 records made that
    // 64 times (~767M).
    const Bytes font = buildFont(0x00010000UL, trueTypeTables(sharedCmap(zeroGroups(65536), 64)));
    CHECK(check(font) == kFontBadCmap);
    CHECK(vietnameseCodePointCount() * 65536UL > kMaxCmapLookupSteps);

    // The same 64 records on a normal Vietnamese subtable: read once, the font passes.
    FontFileInfo info;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(sharedCmap(format12(vietnamese()), 64))),
                  &info) == kFontOk);
    CHECK(info.coversVietnamese);
}

TEST_CASE("a large sorted format 12 subtable stays far below the lookup budget")
{
    // A big real font: the Vietnamese letters, then 65,000 groups above U+1EF9 (CJK-like). The
    // search stops at the first group past each code point, so the font passes.
    std::vector<unsigned long> points = vietnamese();
    for (unsigned long i = 0; i < 65000UL; ++i) {
        points.push_back(0x20000UL + i);
    }
    FontFileInfo info;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format12(points), 3, 10))),
                  &info) == kFontOk);
    CHECK(info.coversVietnamese);

    // The same table without the Vietnamese letters: every lookup stops at the first group.
    std::vector<unsigned long> high;
    for (unsigned long i = 0; i < 65000UL; ++i) {
        high.push_back(0x20000UL + i);
    }
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format12(high), 3, 10))),
                  &info) == kFontOk);
    CHECK(info.missingVietnamese == vietnameseCodePointCount());
}

TEST_CASE("an unsorted format 12 subtable cannot hide a glyph behind a later group")
{
    // Groups must be sorted (OpenType spec): a group past the code point ends the search, so
    // 'A' listed after 'Z' is not found. The file is still valid; only the coverage is lower.
    std::vector<unsigned long> points;
    points.push_back(0x5A);
    points.push_back(0x41);
    FontFileInfo info;
    REQUIRE(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format12(points), 3, 10))),
                  &info) == kFontOk);
    CHECK(info.missingVietnamese == vietnameseCodePointCount());
}

TEST_CASE("a format 4 subtable with many segments below each code point hits the budget")
{
    // 32,766 one-point segments all ending at U+0000 before the 0xFFFF end segment: each lookup
    // walks them all (vietnameseCodePointCount() x 32,767 > the budget) -> refused, and quickly.
    std::vector<unsigned long> points(32766UL, 0UL);
    CHECK(check(buildFont(0x00010000UL, trueTypeTables(cmapTable(format4(points), 3, 1)))) ==
          kFontBadCmap);
}

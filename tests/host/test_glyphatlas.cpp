#include "doctest.h"

#include <climits>

#include "core/glyphatlas.h"

using namespace berryreader::core;

TEST_CASE("glyph atlas places glyphs on shelves left to right")
{
    ShelfGlyphAtlas atlas(32, 32, 1);
    AtlasRegion r;
    REQUIRE(atlas.insert(GlyphKey(0, 1, 16), 10, 10, &r));
    CHECK(r.x == 0);
    CHECK(r.y == 0);
    CHECK(r.width == 10);
    CHECK(r.height == 10);
    REQUIRE(atlas.insert(GlyphKey(0, 2, 16), 10, 8, &r));
    CHECK(r.x == 11);
    CHECK(r.y == 0);
    // Third does not fit on the first shelf (22 + 11 > 32): a new shelf below.
    REQUIRE(atlas.insert(GlyphKey(0, 3, 16), 10, 10, &r));
    CHECK(r.x == 0);
    CHECK(r.y == 11);
    REQUIRE(atlas.insert(GlyphKey(0, 4, 16), 10, 10, &r));
    CHECK(r.x == 11);
    CHECK(r.y == 11);
    // A short glyph goes on the first shelf with room, not a new one.
    REQUIRE(atlas.insert(GlyphKey(0, 5, 16), 4, 4, &r));
    CHECK(r.x == 22);
    CHECK(r.y == 0);
    CHECK(atlas.size() == 5);
    CHECK(atlas.usedArea() == 11 * 11 + 11 * 9 + 2 * 11 * 11 + 5 * 5);
    CHECK(atlas.width() == 32);
    CHECK(atlas.height() == 32);
}

TEST_CASE("glyph atlas returns the existing place for a known glyph")
{
    ShelfGlyphAtlas atlas(64, 64, 0);
    AtlasRegion first;
    AtlasRegion again;
    REQUIRE(atlas.insert(GlyphKey(1, 7, 20), 5, 6, &first));
    REQUIRE(atlas.insert(GlyphKey(1, 7, 20), 50, 60, &again));
    CHECK(again.x == first.x);
    CHECK(again.width == 5);
    CHECK(atlas.size() == 1);
    AtlasRegion found;
    CHECK(atlas.find(GlyphKey(1, 7, 20), &found));
    CHECK(found.height == 6);
    CHECK_FALSE(atlas.find(GlyphKey(1, 7, 21), &found));
}

TEST_CASE("glyph atlas refuses what cannot fit and reports a full atlas")
{
    ShelfGlyphAtlas atlas(16, 16, 0);
    AtlasRegion r;
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), 0, 5, &r));
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), 5, -1, &r));
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), 17, 5, &r));
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), 5, 17, &r));
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), INT_MAX, INT_MAX, &r));
    REQUIRE(atlas.insert(GlyphKey(0, 1, 1), 16, 16, &r));
    CHECK_FALSE(atlas.insert(GlyphKey(0, 2, 1), 1, 1, &r));
    atlas.clear();
    CHECK(atlas.size() == 0);
    CHECK(atlas.usedArea() == 0);
    CHECK(atlas.insert(GlyphKey(0, 2, 1), 1, 1, &r));
    CHECK(r.x == 0);
    CHECK(r.y == 0);
}

TEST_CASE("glyph atlas with no area holds nothing")
{
    ShelfGlyphAtlas atlas(-4, 0, -1);
    AtlasRegion r;
    CHECK(atlas.width() == 0);
    CHECK_FALSE(atlas.insert(GlyphKey(0, 1, 1), 1, 1, &r));
}

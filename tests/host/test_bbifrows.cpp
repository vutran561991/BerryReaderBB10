#include "doctest.h"

#include "core/bbifrows.h"
#include "core/tocview.h"

using namespace berryreader::core;

namespace {

BbifChapterEntry chapter(const char *href, const char *title, unsigned long codepoints)
{
    BbifChapterEntry entry;
    entry.href = href;
    entry.title = title;
    entry.codepoints = codepoints;
    return entry;
}

BbifTocEntry tocEntry(int level, const char *title, const char *href, const char *fragment)
{
    BbifTocEntry entry;
    entry.level = level;
    entry.title = title;
    entry.href = href;
    entry.fragment = fragment;
    return entry;
}

} // namespace

TEST_CASE("chapter rows follow the manifest order with a gapless spine index")
{
    BbifManifest manifest;
    manifest.chapters.push_back(chapter("a.xhtml", "One", 100));
    manifest.chapters.push_back(chapter("b.xhtml", "", 0));
    const std::vector<ChapterRowData> rows = chapterRowsFromManifest(manifest);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].spineIndex == 0);
    CHECK(rows[0].href == "a.xhtml");
    CHECK(rows[0].title == "One");
    CHECK(rows[0].charCount == 100);
    CHECK(rows[1].spineIndex == 1);
    CHECK(rows[1].charCount == 0);
}

TEST_CASE("an empty manifest has no chapter rows")
{
    CHECK(chapterRowsFromManifest(BbifManifest()).empty());
}

TEST_CASE("a huge code-point count is clamped to the int range")
{
    BbifManifest manifest;
    manifest.chapters.push_back(chapter("a", "", 0xfffffffful));
    const std::vector<ChapterRowData> rows = chapterRowsFromManifest(manifest);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].charCount == 0x7fffffff);
}

TEST_CASE("toc rows keep the fragment in the stored link")
{
    std::vector<BbifTocEntry> toc;
    toc.push_back(tocEntry(0, "Start", "a.xhtml", ""));
    toc.push_back(tocEntry(1, "Part", "a.xhtml", "p1"));
    const std::vector<TocRowData> rows = tocRowsFromBbif(toc);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].href == "a.xhtml");
    CHECK(rows[0].position == 0);
    CHECK(rows[1].href == "a.xhtml#p1");
    CHECK(rows[1].position == 1);
    CHECK(rows[1].level == 1);
}

TEST_CASE("toc rows skip an empty href, clamp the level and stay gapless")
{
    std::vector<BbifTocEntry> toc;
    toc.push_back(tocEntry(-3, "A", "a", ""));
    toc.push_back(tocEntry(2, "skipped", "", "x"));
    toc.push_back(tocEntry(99, "B", "b", ""));
    const std::vector<TocRowData> rows = tocRowsFromBbif(toc);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].level == 0);
    CHECK(rows[1].level == kMaxTocLevel);
    CHECK(rows[1].position == 1);
}

TEST_CASE("toc rows are bounded")
{
    std::vector<BbifTocEntry> toc(kMaxStoredTocRows + 10, tocEntry(0, "t", "h", ""));
    CHECK(tocRowsFromBbif(toc).size() == kMaxStoredTocRows);
}

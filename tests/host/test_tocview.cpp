#include "doctest.h"

#include <string>
#include <vector>

#include "core/tocview.h"

using namespace berryreader::core;

namespace {

std::vector<std::string> hrefs()
{
    std::vector<std::string> out;
    out.push_back("OEBPS/a.xhtml");
    out.push_back("OEBPS/b.xhtml");
    out.push_back("OEBPS/c.xhtml");
    return out;
}

std::vector<std::string> titles()
{
    std::vector<std::string> out;
    out.push_back("Mo dau");
    out.push_back("");
    return out;  // shorter than the spine on purpose
}

} // namespace

TEST_CASE("stored rows map to spine indexes and keep safe fragments")
{
    std::vector<TocRow> rows;
    rows.push_back(TocRow(0, "Chuong 1", "OEBPS/a.xhtml"));
    rows.push_back(TocRow(1, "Muc 1.1", "OEBPS/a.xhtml#sec-1.1"));
    rows.push_back(TocRow(0, "Chuong 3", "OEBPS/c.xhtml#top"));
    const std::vector<TocItem> items = buildTocItems(rows, hrefs(), titles());
    REQUIRE(items.size() == 3);
    CHECK(items[0].spineIndex == 0);
    CHECK(items[0].fragment.empty());
    CHECK(items[0].title == "Chuong 1");
    CHECK(items[1].level == 1);
    CHECK(items[1].spineIndex == 0);
    CHECK(items[1].fragment == "sec-1.1");
    CHECK(items[2].spineIndex == 2);
    CHECK(items[2].fragment == "top");
}

TEST_CASE("unknown paths are skipped, unsafe fragments dropped, levels clamped")
{
    std::vector<TocRow> rows;
    rows.push_back(TocRow(0, "Gone", "OEBPS/missing.xhtml"));
    rows.push_back(TocRow(0, "Prefix", "OEBPS/a.xhtm"));
    rows.push_back(TocRow(-3, "Neg", "OEBPS/b.xhtml#a\"b"));
    rows.push_back(TocRow(42, "", "OEBPS/a.xhtml#"));
    const std::vector<TocItem> items = buildTocItems(rows, hrefs(), titles());
    REQUIRE(items.size() == 2);
    CHECK(items[0].spineIndex == 1);
    CHECK(items[0].level == 0);
    CHECK(items[0].fragment.empty());
    CHECK(items[1].level == kMaxTocLevel);
    CHECK(items[1].fragment.empty());
    CHECK(items[1].title == "Mo dau");   // empty row title: the chapter's title
}

TEST_CASE("no usable row: one entry per chapter (the TXT / MOBI 6 'Chapter n' fallback)")
{
    std::vector<TocItem> items = buildTocItems(std::vector<TocRow>(), hrefs(), titles());
    REQUIRE(items.size() == 3);
    CHECK(items[0].title == "Mo dau");
    CHECK(items[1].title.empty());
    CHECK(items[2].title.empty());       // no title: the UI shows "Chapter 3"
    CHECK(items[2].spineIndex == 2);
    CHECK(items[2].level == 0);

    std::vector<TocRow> unusable;
    unusable.push_back(TocRow(0, "x", "elsewhere.xhtml"));
    CHECK(buildTocItems(unusable, hrefs(), titles()).size() == 3);
    CHECK(buildTocItems(unusable, std::vector<std::string>(), titles()).empty());
}

TEST_CASE("a duplicated chapter href resolves to its first spine index")
{
    std::vector<std::string> spine = hrefs();
    spine.push_back("OEBPS/a.xhtml");
    std::vector<TocRow> rows;
    rows.push_back(TocRow(0, "A", "OEBPS/a.xhtml"));
    const std::vector<TocItem> items = buildTocItems(rows, spine, titles());
    REQUIRE(items.size() == 1);
    CHECK(items[0].spineIndex == 0);
}

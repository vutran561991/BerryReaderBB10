#include "doctest.h"

#include "core/anchor.h"

using namespace berryreader::core;

TEST_CASE("content version is a stable 8 digit hex tag")
{
    CHECK(contentVersionOf("") == "811c9dc5");   // FNV-1a offset basis
    CHECK(contentVersionOf("a") == "e40c292c");   // known FNV-1a 32 value
    CHECK(contentVersionOf("<p>Xin chao</p>") == contentVersionOf("<p>Xin chao</p>"));
    CHECK(contentVersionOf("<p>Xin chao</p>") != contentVersionOf("<p>Xin chao!</p>"));
    CHECK(contentVersionOf("abc").size() == 8);
}

TEST_CASE("a default anchor is the start of the first chapter")
{
    const Anchor a;
    CHECK(a.chapterHref.empty());
    CHECK(a.spineIndex == 0);
    CHECK(a.charOffset == 0);
}

TEST_CASE("makeAnchor keeps good values")
{
    const Anchor a = makeAnchor("ch1.xhtml", 3, 1234, "Xin chao cac ban", "deadbeef");
    CHECK(a.chapterHref == "ch1.xhtml");
    CHECK(a.spineIndex == 3);
    CHECK(a.charOffset == 1234);
    CHECK(a.snippet == "Xin chao cac ban");
    CHECK(a.contentVersion == "deadbeef");
}

TEST_CASE("makeAnchor bounds and cleans untrusted input")
{
    Anchor a = makeAnchor("a\tb\nc", -4, -9, "x\ty", "v\x01");
    CHECK(a.chapterHref == "a b c");
    CHECK(a.spineIndex == 0);
    CHECK(a.charOffset == 0);
    CHECK(a.snippet == "x y");
    CHECK(a.contentVersion == "v ");

    a = makeAnchor(std::string(2000, 'h'), 1, kAnchorMaxOffset + 5, std::string(500, 's'),
                   std::string(500, 'v'));
    CHECK(a.chapterHref.size() == kAnchorHrefMax);
    CHECK(a.charOffset == kAnchorMaxOffset);
    CHECK(a.snippet.size() == kAnchorSnippetMax);
    CHECK(a.contentVersion.size() == kAnchorVersionMax);
}

TEST_CASE("the snippet is never cut inside a UTF-8 character")
{
    // 39 ASCII bytes then a 3 byte character: the cut at 40 would split it.
    const std::string text = std::string(39, 'a') + "\xE1\xBA\xA1" + "tail";
    const Anchor a = makeAnchor("c", 0, 0, text, "v");
    CHECK(a.snippet == std::string(39, 'a'));

    // A character that ends exactly at the limit is kept.
    const std::string fits = std::string(37, 'a') + "\xE1\xBA\xA1" + "tail";
    CHECK(makeAnchor("c", 0, 0, fits, "v").snippet == std::string(37, 'a') + "\xE1\xBA\xA1");
}

TEST_CASE("an anchor matches only the same chapter and content version")
{
    const Anchor a = makeAnchor("ch1", 0, 50, "x", "v1");
    CHECK(anchorMatchesChapter(a, "ch1", "v1"));
    CHECK_FALSE(anchorMatchesChapter(a, "ch2", "v1"));
    CHECK_FALSE(anchorMatchesChapter(a, "ch1", "v2"));
    CHECK_FALSE(anchorMatchesChapter(Anchor(), "", ""));
}

TEST_CASE("offsets are clamped into the chapter")
{
    CHECK(clampAnchorOffset(50, 100) == 50);
    CHECK(clampAnchorOffset(100, 100) == 100);
    CHECK(clampAnchorOffset(101, 100) == 100);
    CHECK(clampAnchorOffset(-3, 100) == 0);
    CHECK(clampAnchorOffset(5, 0) == 0);
    CHECK(clampAnchorOffset(5, -1) == 0);
}

TEST_CASE("progress comes from the offset and never overflows")
{
    CHECK(anchorProgressPermille(0, 1000) == 0);
    CHECK(anchorProgressPermille(250, 1000) == 250);
    CHECK(anchorProgressPermille(1000, 1000) == 1000);
    CHECK(anchorProgressPermille(2000, 1000) == 1000);
    CHECK(anchorProgressPermille(10, 0) == 0);
    CHECK(anchorProgressPermille(50000000, kAnchorMaxOffset) == 500);

    CHECK(progressPercent(0, 1000, false) == 0);
    CHECK(progressPercent(555, 1000, false) == 55);
    CHECK(progressPercent(999, 1000, false) == 99);
    CHECK(progressPercent(900, 1000, true) == 100);
    CHECK(progressPercent(0, 0, false) == 0);
}

TEST_CASE("the href is never cut inside a UTF-8 character")
{
    // 511 ASCII bytes then a 3 byte character: the cut at 512 would split it.
    const std::string href = std::string(511, 'a') + "\xE1\xBA\xA1" + "tail";
    CHECK(makeAnchor(href, 0, 0, "s", "v").chapterHref == std::string(511, 'a'));

    // A character that ends exactly at the limit is kept.
    const std::string fits = std::string(509, 'a') + "\xE1\xBA\xA1" + "tail";
    CHECK(makeAnchor(fits, 0, 0, "s", "v").chapterHref == std::string(509, 'a') + "\xE1\xBA\xA1");
}

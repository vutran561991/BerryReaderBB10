#include "doctest.h"

#include <string>
#include <vector>

#include "core/anchor.h"
#include "core/bookmarks.h"

using namespace berryreader::core;

namespace {

Anchor at(const char *href, int offset, const char *version = "0123abcd")
{
    return makeAnchor(href, 1, offset, "snippet", version);
}

} // namespace

TEST_CASE("a new position is added; the same chapter text and offset is a duplicate")
{
    std::vector<Anchor> existing;
    CHECK(decideBookmarkAdd(existing, at("ch1.xhtml", 10)) == kBookmarkAdded);
    existing.push_back(at("ch1.xhtml", 10));
    CHECK(decideBookmarkAdd(existing, at("ch1.xhtml", 10)) == kBookmarkDuplicate);
    // Another offset, another chapter, or the same offset on different text are new places.
    CHECK(decideBookmarkAdd(existing, at("ch1.xhtml", 11)) == kBookmarkAdded);
    CHECK(decideBookmarkAdd(existing, at("ch2.xhtml", 10)) == kBookmarkAdded);
    CHECK(decideBookmarkAdd(existing, at("ch1.xhtml", 10, "ffffffff")) == kBookmarkAdded);
    // Offset 0 (the top of a chapter) is a valid place.
    CHECK(decideBookmarkAdd(existing, at("ch1.xhtml", 0)) == kBookmarkAdded);
}

TEST_CASE("a position without a chapter or a measured text cannot be bookmarked")
{
    const std::vector<Anchor> none;
    CHECK(decideBookmarkAdd(none, Anchor()) == kBookmarkNoPosition);
    CHECK(decideBookmarkAdd(none, at("", 5)) == kBookmarkNoPosition);
    CHECK(decideBookmarkAdd(none, at("ch1.xhtml", 5, "")) == kBookmarkNoPosition);
}

TEST_CASE("the per-book limit is checked after the duplicate rule")
{
    std::vector<Anchor> full;
    for (std::size_t i = 0; i < kMaxBookmarksPerBook - 1; ++i) {
        full.push_back(at("ch1.xhtml", static_cast<int>(i)));
    }
    CHECK(decideBookmarkAdd(full, at("ch2.xhtml", 0)) == kBookmarkAdded);   // the last one fits
    full.push_back(at("ch2.xhtml", 0));
    CHECK(full.size() == kMaxBookmarksPerBook);
    CHECK(decideBookmarkAdd(full, at("ch3.xhtml", 0)) == kBookmarkLimit);
    CHECK(decideBookmarkAdd(full, at("ch1.xhtml", 3)) == kBookmarkDuplicate);
}

TEST_CASE("the preview cleans white space and control characters")
{
    CHECK(bookmarkPreview("") == "");
    CHECK(bookmarkPreview("   \t\n ") == "");
    CHECK(bookmarkPreview("  Ch\xC6\xB0\xC6\xA1ng   hai,\t\xC4\x91o\xE1\xBA\xA1n \n") ==
          "Ch\xC6\xB0\xC6\xA1ng hai, \xC4\x91o\xE1\xBA\xA1n");
    CHECK(bookmarkPreview(std::string("a\x01\x7f" "b", 4)) == "a b");
    CHECK(bookmarkPreview("plain") == "plain");
}

TEST_CASE("the preview never starts or ends inside a UTF-8 character")
{
    // Starts with the two continuation bytes of a cut "ữ" (E1 BB AF).
    CHECK(bookmarkPreview("\xBB\xAF" "abc") == "abc");
    // 39 ASCII letters then a 3-byte character: the character does not fit in 40 bytes.
    const std::string longText = std::string(39, 'x') + "\xE1\xBB\xAF" + "tail";
    const std::string cut = bookmarkPreview(longText);
    CHECK(cut == std::string(39, 'x'));
    CHECK(cut.size() <= kBookmarkPreviewMax);
    // Exactly the limit is kept whole; a space at the cut is dropped.
    CHECK(bookmarkPreview(std::string(40, 'y')) == std::string(40, 'y'));
    CHECK(bookmarkPreview(std::string(39, 'z') + " more words") == std::string(39, 'z'));
    CHECK(bookmarkPreview(std::string(100, 'q')).size() == kBookmarkPreviewMax);
}

TEST_CASE("result names are stable")
{
    CHECK(std::string(bookmarkAddResultName(kBookmarkAdded)) == "added");
    CHECK(std::string(bookmarkAddResultName(kBookmarkDuplicate)) == "duplicate");
    CHECK(std::string(bookmarkAddResultName(kBookmarkLimit)) == "limit");
    CHECK(std::string(bookmarkAddResultName(kBookmarkNoPosition)) == "no_position");
    CHECK(std::string(bookmarkAddResultName(kBookmarkFailed)) == "failed");
    CHECK(std::string(bookmarkAddResultName(static_cast<BookmarkAddResult>(42))) == "unknown");
}

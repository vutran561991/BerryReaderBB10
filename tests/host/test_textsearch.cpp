#include "doctest.h"

#include <string>
#include <vector>

#include "core/textsearch.h"
#include "core/textshaping.h"

using namespace berryreader::core;

namespace {

/** UTF-8 of one code point; keeps non-ASCII text out of string literals. */
std::string U(unsigned long cp)
{
    std::string out;
    appendUtf8(&out, cp);
    return out;
}

FoldedText query(const std::string &text)
{
    FoldedText folded;
    REQUIRE(normaliseQuery(text, &folded) == kQueryOk);
    return folded;
}

std::vector<TextMatch> search(const std::string &block, const std::string &q, std::size_t cap = 100)
{
    std::vector<TextMatch> matches;
    findAll(block, query(q), cap, &matches);
    return matches;
}

} // namespace

TEST_CASE("cafe matches cafe, caf-e-acute and CAF-E-ACUTE, precomposed or decomposed")
{
    const std::string precomposed = "caf" + U(0xE9);
    const std::string upper = "CAF" + U(0xC9);
    const std::string decomposed = "cafe" + U(0x301);
    CHECK(search("I like cafe", "cafe").size() == 1);
    CHECK(search("I like " + precomposed, "cafe").size() == 1);
    CHECK(search("I like " + upper, "cafe").size() == 1);
    CHECK(search("I like " + decomposed, "cafe").size() == 1);
    // The other direction: the query carries the accent, the text does not.
    CHECK(search("I like cafe", precomposed).size() == 1);
    CHECK(search("I like CAFE", upper).size() == 1);
    CHECK(search("nothing here", "cafe").empty());
}

TEST_CASE("Vietnamese letters match with and without tone marks, precomposed or decomposed")
{
    // "Viet Nam" with e-circumflex-dot-below (U+1EC7), and the same letter as e + U+0323 + U+0302.
    const std::string precomposed = "Vi" + U(0x1EC7) + "t Nam";
    const std::string decomposed = "Vie" + U(0x323) + U(0x302) + "t Nam";
    CHECK(search(precomposed, "viet nam").size() == 1);
    CHECK(search(decomposed, "viet nam").size() == 1);
    CHECK(search("viet nam", precomposed).size() == 1);

    // u-horn-tilde (U+1EEF) and the decomposed u + horn (U+031B) + tilde (U+0303).
    CHECK(search("th" + U(0x1EEF) + "a", "thua").size() == 1);
    CHECK(search("thu" + U(0x31B) + U(0x303) + "a", "thua").size() == 1);
    CHECK(search("thua", "th" + U(0x1EEF) + "a").size() == 1);

    // d-stroke, capital and small.
    CHECK(search(U(0x110) + U(0x1B0) + U(0x1EDD) + "ng", "duong").size() == 1);
    CHECK(search("duong", U(0x111) + "uong").size() == 1);
}

TEST_CASE("every folded Vietnamese letter becomes a plain ASCII letter")
{
    for (unsigned long cp = 0x1EA0; cp <= 0x1EF9; ++cp) {
        const unsigned long folded = foldCodepoint(cp);
        CHECK(folded >= 'a');
        CHECK(folded <= 'y');
    }
    for (unsigned long cp = 0xC0; cp <= 0x17F; ++cp) {
        const unsigned long folded = foldCodepoint(cp);
        CHECK(folded != 0);
        CHECK_FALSE((folded >= 'A' && folded <= 'Z'));
    }
}

TEST_CASE("foldCodepoint covers ASCII, Latin, Greek, Cyrillic, white space and marks")
{
    CHECK(foldCodepoint('A') == 'a');
    CHECK(foldCodepoint('z') == 'z');
    CHECK(foldCodepoint('7') == '7');
    CHECK(foldCodepoint(0) == 0);
    CHECK(foldCodepoint(0x301) == 0);
    CHECK(foldCodepoint(0x36F) == 0);
    CHECK(foldCodepoint(0x370) == 0x370);
    // White space of every kind is one space.
    CHECK(foldCodepoint('\n') == ' ');
    CHECK(foldCodepoint('\t') == ' ');
    CHECK(foldCodepoint(0xA0) == ' ');
    CHECK(foldCodepoint(0x85) == ' ');
    CHECK(foldCodepoint(0x2003) == ' ');
    CHECK(foldCodepoint(0x3000) == ' ');
    // Letters with a base letter.
    CHECK(foldCodepoint(0xC0) == 'a');
    CHECK(foldCodepoint(0xFF) == 'y');
    CHECK(foldCodepoint(0xD8) == 'o');
    CHECK(foldCodepoint(0x141) == 'l');
    CHECK(foldCodepoint(0x178) == 'y');
    CHECK(foldCodepoint(0x17D) == 'z');
    CHECK(foldCodepoint(0x1A0) == 'o');
    CHECK(foldCodepoint(0x1AF) == 'u');
    CHECK(foldCodepoint(0x1CD) == 'a');
    CHECK(foldCodepoint(0x1CF) == 'i');
    CHECK(foldCodepoint(0x1D1) == 'o');
    CHECK(foldCodepoint(0x1D5) == 'u');
    // Letters with no base letter keep a lower case form; signs are left alone.
    CHECK(foldCodepoint(0xC6) == 0xE6);
    CHECK(foldCodepoint(0xDE) == 0xFE);
    CHECK(foldCodepoint(0xDF) == 0xDF);
    CHECK(foldCodepoint(0xD7) == 0xD7);
    CHECK(foldCodepoint(0xF7) == 0xF7);
    CHECK(foldCodepoint(0x132) == 0x133);
    CHECK(foldCodepoint(0x152) == 0x153);
    CHECK(foldCodepoint(0x138) == 0x138);
    // Greek and Cyrillic capitals.
    CHECK(foldCodepoint(0x3A3) == 0x3C3);
    CHECK(foldCodepoint(0x3A2) == 0x3A2);
    CHECK(foldCodepoint(0x414) == 0x434);
    CHECK(foldCodepoint(0x401) == 0x451);
    // Outside every range: unchanged.
    CHECK(foldCodepoint(0x4E2D) == 0x4E2D);
    CHECK(foldCodepoint(0x1F600) == 0x1F600);
}

TEST_CASE("white space differences do not hide a match")
{
    CHECK(search("one\ntwo", "one two").size() == 1);
    CHECK(search("one" + U(0xA0) + "two", "one two").size() == 1);
}

TEST_CASE("queries are validated, trimmed and folded")
{
    FoldedText folded;
    CHECK(normaliseQuery("", &folded) == kQueryTooShort);
    CHECK(normaliseQuery("a", &folded) == kQueryTooShort);
    CHECK(normaliseQuery("   a  ", &folded) == kQueryTooShort);
    CHECK(normaliseQuery("  \t\n ", &folded) == kQueryTooShort);
    CHECK(folded.points.empty());
    // One letter plus a mark is still one letter once folded.
    CHECK(normaliseQuery("e" + U(0x301), &folded) == kQueryTooShort);

    REQUIRE(normaliseQuery("  Ab \n", &folded) == kQueryOk);
    REQUIRE(folded.points.size() == 2);
    CHECK(folded.points[0] == 'a');
    CHECK(folded.points[1] == 'b');
    CHECK(folded.originalLength == 2);

    REQUIRE(normaliseQuery("a  b", &folded) == kQueryOk);  // inner white space is kept
    CHECK(folded.points.size() == 4);

    CHECK(normaliseQuery(std::string(kMaxQueryBytes, 'a'), &folded) == kQueryOk);
    CHECK(normaliseQuery(std::string(kMaxQueryBytes + 1, 'a'), &folded) == kQueryTooLong);
    CHECK(folded.points.empty());
    // The byte cap counts after trimming.
    CHECK(normaliseQuery("  " + std::string(kMaxQueryBytes, 'a') + "  ", &folded) == kQueryOk);
}

TEST_CASE("invalid UTF-8 in a query is refused and in a block never crashes")
{
    FoldedText folded;
    CHECK(normaliseQuery("ab\xFF" "cd", &folded) == kQueryInvalid);
    CHECK(normaliseQuery("ab" + U(0xFFFD), &folded) == kQueryInvalid);
    CHECK(normaliseQuery("\xC3", &folded) == kQueryInvalid);  // truncated sequence

    std::string block = "ab\xFF" "cd \xE2\x82 ef \xC0\x80 gh";
    block.push_back('\xF4');
    CHECK(search(block, "cd").size() == 1);
    CHECK(search(block, "gh").size() == 1);
    FoldedText f;
    foldText(block, &f);
    CHECK(f.points.size() == f.origin.size());
    CHECK(f.originalLength >= f.points.size());
}

TEST_CASE("offsets map back to original code points across dropped marks")
{
    // "Cafe" + U+0301 + " au lait": code points C0 a1 f2 e3 U+0301=4 ' '=5 a6 u7 ' '8 l9 a10 i11 t12
    const std::string block = "Cafe" + U(0x301) + " au lait";
    std::vector<TextMatch> m = search(block, "cafe");
    REQUIRE(m.size() == 1);
    CHECK(m[0].start == 0);
    CHECK(m[0].length == 5);  // includes the mark after the last letter

    m = search(block, "au");
    REQUIRE(m.size() == 1);
    CHECK(m[0].start == 6);
    CHECK(m[0].length == 2);

    m = search(block, "lait");
    REQUIRE(m.size() == 1);
    CHECK(m[0].start == 9);
    CHECK(m[0].length == 4);  // ends at the text end

    // A mark in the middle of the match and a mark at the very end of the text.
    m = search("x" + std::string("e") + U(0x301), "xe");
    REQUIRE(m.size() == 1);
    CHECK(m[0].start == 0);
    CHECK(m[0].length == 3);
    m = search("Th" + U(0x1ECB) + " Nam", "thi n");
    REQUIRE(m.size() == 1);
    CHECK(m[0].start == 0);
    CHECK(m[0].length == 5);
}

TEST_CASE("matches are found left to right without overlap and the cap is honoured")
{
    std::vector<TextMatch> m = search("aaaaa", "aa");
    REQUIRE(m.size() == 2);
    CHECK(m[0].start == 0);
    CHECK(m[1].start == 2);

    m = search("abab abab", "ab", 3);
    CHECK(m.size() == 3);
    CHECK(search("abab", "ab", 0).empty());
    CHECK(search("a", "ab").empty());       // query longer than the block
    CHECK(search("", "ab").empty());

    FoldedText none;
    std::vector<TextMatch> out;
    out.push_back(TextMatch(1, 1));
    findAll("anything", none, 10, &out);    // an empty needle finds nothing
    CHECK(out.empty());
}

TEST_CASE("a caller stops at 100 results with a counting visitor")
{
    const FoldedText q = query("cafe");
    std::size_t results = 0;
    bool truncated = false;
    for (int block = 0; block < 150 && !truncated; ++block) {
        std::vector<TextMatch> found;
        // Ask for one more than the room left, so "more exist" is known.
        findAll("Cafe, cafe and CAFE", q, kMaxSearchResults - results + 1, &found);
        for (std::size_t i = 0; i < found.size(); ++i) {
            if (results == kMaxSearchResults) {
                truncated = true;
                break;
            }
            ++results;
        }
    }
    CHECK(results == kMaxSearchResults);
    CHECK(truncated);
}

TEST_CASE("snippet keeps context, marks cuts and collapses white space")
{
    const std::string text = "The quick brown fox jumps over the lazy dog";
    Snippet s = makeSnippet(text, 16, 3, 6);
    CHECK(s.before == U(0x2026) + "brown ");
    CHECK(s.match == "fox");
    CHECK(s.after == " jumps" + U(0x2026));

    // Whole text inside the window: no ellipsis at all.
    s = makeSnippet(text, 4, 5, 100);
    CHECK(s.before == "The ");
    CHECK(s.match == "quick");
    CHECK(s.after == " brown fox jumps over the lazy dog");

    // Match at the very start and at the very end.
    s = makeSnippet(text, 0, 3, 4);
    CHECK(s.before.empty());
    CHECK(s.match == "The");
    CHECK(s.after == " qui" + U(0x2026));
    s = makeSnippet(text, 40, 3, 4);
    CHECK(s.before == U(0x2026) + "azy ");
    CHECK(s.match == "dog");
    CHECK(s.after.empty());

    s = makeSnippet("foo\n\n  bar baz", 7, 3, 10);
    CHECK(s.before == "foo ");
    CHECK(s.match == "bar");
    CHECK(s.after == " baz");

    // White space at the edges of the window disappears.
    s = makeSnippet("   hello   ", 3, 5, 10);
    CHECK(s.before.empty());
    CHECK(s.match == "hello");
    CHECK(s.after.empty());
}

TEST_CASE("snippet works on multi-byte text and clamps out-of-range arguments")
{
    const std::string text = "Vi" + U(0x1EC7) + "t Nam " + U(0x111) + U(0x1EB9) + "p";
    Snippet s = makeSnippet(text, 0, 4, 2);
    CHECK(s.match == "Vi" + U(0x1EC7) + "t");
    CHECK(s.after == " N" + U(0x2026));

    s = makeSnippet(text, 500, 10, 3);  // start past the end: empty match at the end
    CHECK(s.match.empty());
    CHECK(s.after.empty());
    CHECK(s.before == U(0x2026) + U(0x111) + U(0x1EB9) + "p");

    s = makeSnippet(text, 9, 500, 3);   // length past the end
    CHECK(s.match == U(0x111) + U(0x1EB9) + "p");

    s = makeSnippet("", 0, 0, 5);
    CHECK(s.before.empty());
    CHECK(s.match.empty());
    CHECK(s.after.empty());
}

TEST_CASE("snippet size is bounded whatever the input")
{
    const std::string text(1000, 'x');
    const Snippet s = makeSnippet(text, 500, 300, 100000);
    CHECK(codepointCount(s.match) == kMaxSnippetMatch);
    CHECK(codepointCount(s.before) == kMaxSnippetRadius + 1);  // plus the ellipsis
    CHECK(codepointCount(s.after) == kMaxSnippetRadius + 1);
}

TEST_CASE("snippetToHtml escapes every part and adds only the bold tag around the match")
{
    Snippet s;
    s.before = "a < b & ";
    s.match = "\"cafe\"";
    s.after = " <script>alert('x')</script> > end";
    const std::string html = snippetToHtml(s);
    CHECK(html == "a &lt; b &amp; <b>&quot;cafe&quot;</b> &lt;script&gt;alert(&#39;x&#39;)&lt;/script&gt; &gt; end");
    CHECK(html.find("<script") == std::string::npos);

    // Only our own tag survives, even when the book text contains one.
    s.before.clear();
    s.match = "<b>";
    s.after.clear();
    CHECK(snippetToHtml(s) == "<b>&lt;b&gt;</b>");

    // Plain text and non-ASCII pass through unchanged.
    s.before = "Vi" + U(0x1EC7) + "t ";
    s.match = "Nam";
    s.after = U(0x2026);
    CHECK(snippetToHtml(s) == "Vi" + U(0x1EC7) + "t <b>Nam</b>" + U(0x2026));
}

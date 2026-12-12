#include "doctest.h"

#include <algorithm>
#include <string>

#include "core/textcounter.h"

using namespace berryreader::core;

namespace {

unsigned long countOf(const std::string &markup)
{
    TextCounter counter;
    counter.add(markup.data(), markup.size());
    return counter.count();
}

} // namespace

TEST_CASE("plain text counts characters")
{
    CHECK(countOf("") == 0);
    CHECK(countOf("abc") == 3);
    CHECK(countOf("<p>abc</p>") == 3);
}

TEST_CASE("white space runs count once and the ends are not counted")
{
    CHECK(countOf("  a  \n\t b  ") == 3);                 // "a b"
    CHECK(countOf("<p>a</p>\n<p>b</p>") == 3);            // the line break between blocks
    CHECK(countOf(" \n ") == 0);
}

TEST_CASE("characters are code points, not bytes")
{
    CHECK(countOf("Vi\xE1\xBB\x87t") == 4);               // "Việt"
    CHECK(countOf("\xF0\x9F\x98\x80") == 1);              // one emoji
    CHECK(countOf("\xEF\xBB\xBF" "ab") == 2);             // UTF-8 byte order mark is not text
}

TEST_CASE("entities count as one character")
{
    CHECK(countOf("a&amp;b") == 3);
    CHECK(countOf("a&#233;b") == 3);
    CHECK(countOf("a&nbsp;b") == 3);
    // Not an entity: a lone ampersand, then ordinary text.
    CHECK(countOf("a & b") == 5);
    CHECK(countOf("a &verylongnamethatisnotanentity b") > 5);
}

TEST_CASE("tags, comments, doctype and processing instructions are skipped")
{
    CHECK(countOf("<?xml version=\"1.0\"?><!DOCTYPE html><html><body>ab</body></html>") == 2);
    CHECK(countOf("a<!-- hidden > text -->b") == 2);
    CHECK(countOf("a<!-- x -- y --->b") == 2);
    CHECK(countOf("<p class=\"a>b\" title='>'>cd</p>") == 2);   // '>' inside attribute quotes
    CHECK(countOf("a<br/>b") == 2);
    CHECK(countOf("a<br />b") == 2);
    CHECK(countOf("<IMG SRC=x>ab") == 2);
}

TEST_CASE("script and style content is skipped, also when it holds markup")
{
    CHECK(countOf("a<script>var s = '<b>x</b>'; if (1 < 2) {}</script>b") == 2);
    CHECK(countOf("a<STYLE type=\"text/css\">p { color: red }</STYLE>b") == 2);
    CHECK(countOf("<script>x</scrip>y</script>z") == 1);   // "</scrip>" does not close it
    CHECK(countOf("<script src=\"a.js\"/>abc") == 3);       // self-closing: no raw content
    CHECK(countOf("<script>a<<b</script>c") == 1);
    CHECK(countOf("<script>unterminated") == 0);
}

TEST_CASE("the document title is not reading text")
{
    CHECK(countOf("<html><head><title>Some Title</title></head><body>ab</body></html>") == 2);
    CHECK(countOf("<TITLE>x</TITLE>cd") == 2);
}

TEST_CASE("a less-than sign that opens nothing is text")
{
    CHECK(countOf("1 < 2") == 5);
    CHECK(countOf("a<") == 1);   // an unfinished tag at the end of the input is not counted
}

TEST_CASE("the result does not depend on how the input is split into chunks")
{
    const std::string markup =
        "<?xml version=\"1.0\"?><html><head><style>p{}</style><script>if(a<b){}</script></head>"
        "<body><!-- c --><p class=\"x\">Vi\xE1\xBB\x87t &amp; Nam</p>\n<p>  end  </p></body></html>";
    const unsigned long whole = countOf(markup);
    CHECK(whole > 0);
    for (std::size_t chunk = 1; chunk < 12; ++chunk) {
        TextCounter counter;
        for (std::size_t i = 0; i < markup.size(); i += chunk) {
            counter.add(markup.data() + i, std::min(chunk, markup.size() - i));
        }
        CHECK(counter.count() == whole);
    }
}

TEST_CASE("UTF-16 chapters are not supported and count zero")
{
    TextCounter little;
    const std::string le("\xFF\xFE<\0p\0>\0a\0", 10);
    little.add(le.data(), le.size());
    CHECK_FALSE(little.supported());
    CHECK(little.count() == 0);

    TextCounter big;
    const std::string be("\xFE\xFF\0<\0p\0>\0a", 9);
    big.add(be.data(), be.size());
    CHECK_FALSE(big.supported());
    CHECK(big.count() == 0);

    // More input after the refusal changes nothing.
    big.add("abc", 3);
    CHECK(big.count() == 0);

    TextCounter ok;
    ok.add("ab", 2);
    CHECK(ok.supported());
}

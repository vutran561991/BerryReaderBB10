#include "doctest.h"

#include <string>
#include <vector>

#include "core/txtsplitter.h"

using namespace berryreader::core;

namespace {

struct Stored {
    std::string fragment;
    unsigned long chars;
};

class Recorder : public TxtChapterSink
{
public:
    explicit Recorder(std::size_t stopAt = static_cast<std::size_t>(-1)) : m_stopAt(stopAt) {}

    bool chapter(std::size_t index, const std::string &fragment, unsigned long charCount)
    {
        CHECK(index == chapters.size());  // chapters arrive in order, without gaps
        if (index >= m_stopAt) {
            return false;
        }
        Stored s;
        s.fragment = fragment;
        s.chars = charCount;
        chapters.push_back(s);
        return true;
    }

    std::vector<Stored> chapters;

private:
    std::size_t m_stopAt;
};

/** Splits `text` in one chunk and returns the first chapter's markup ("" when there is none). */
std::string first(const std::string &text)
{
    Recorder sink;
    TxtSplitter splitter(&sink);
    splitter.add(text.data(), text.size());
    splitter.finish();
    return sink.chapters.empty() ? std::string() : sink.chapters[0].fragment;
}

} // namespace

TEST_CASE("every non-empty line is a paragraph, blank lines are dropped")
{
    CHECK(first("one\ntwo\n\n\nthree") == "<p>one</p>\n<p>two</p>\n<p>three</p>\n");
    CHECK(first("") == "");
    CHECK(first("\n\n  \n\t\n") == "");
}

TEST_CASE("LF, CRLF and CR all end a line, also when CR and LF are in different chunks")
{
    const std::string expected = "<p>a</p>\n<p>b</p>\n<p>c</p>\n";
    CHECK(first("a\nb\nc") == expected);
    CHECK(first("a\r\nb\r\nc") == expected);
    CHECK(first("a\rb\rc") == expected);
    CHECK(first("a\r\n\r\nb\r\nc") == expected);   // CRLF, blank line, CRLF

    Recorder sink;
    TxtSplitter splitter(&sink);
    splitter.add("a\r", 2);
    splitter.add("\nb\r", 3);
    splitter.add("\nc", 2);
    splitter.finish();
    REQUIRE(sink.chapters.size() == 1);
    CHECK(sink.chapters[0].fragment == expected);
}

TEST_CASE("spaces and tabs at the ends of a line are dropped, inner ones kept")
{
    CHECK(first("  \t hello  world \t \n") == "<p>hello  world</p>\n");
}

TEST_CASE("text is escaped and control characters are removed")
{
    CHECK(first("<script>alert(1)</script> & \"x\"") ==
          "<p>&lt;script&gt;alert(1)&lt;/script&gt; &amp; \"x\"</p>\n");
    CHECK(first("a\x01" "b\x7F" "c") == "<p>abc</p>\n");   // control characters and DEL
    CHECK(first("\x01\x02") == "");                         // nothing left
}

TEST_CASE("characters are counted as code points")
{
    Recorder sink;
    TxtSplitter splitter(&sink);
    const std::string text = "Vi\xE1\xBB\x87t\n\xF0\x9F\x98\x80";   // "Việt", one emoji
    splitter.add(text.data(), text.size());
    splitter.finish();
    REQUIRE(sink.chapters.size() == 1);
    CHECK(sink.chapters[0].chars == 5);
    CHECK(splitter.paragraphs() == 2);
}

TEST_CASE("the result does not depend on how the text is chunked")
{
    std::string text;
    for (int i = 0; i < 300; ++i) {
        text += "Ch\xC6\xB0\xC6\xA1ng " + std::string(1, static_cast<char>('a' + i % 26)) + "\r\n\n";
    }
    Recorder whole;
    TxtSplitter a(&whole);
    a.add(text.data(), text.size());
    a.finish();

    Recorder pieces;
    TxtSplitter b(&pieces);
    for (std::size_t i = 0; i < text.size(); i += 7) {
        b.add(text.data() + i, text.size() - i < 7 ? text.size() - i : 7);
    }
    b.finish();
    REQUIRE(whole.chapters.size() == pieces.chapters.size());
    for (std::size_t i = 0; i < whole.chapters.size(); ++i) {
        CHECK(whole.chapters[i].fragment == pieces.chapters[i].fragment);
    }
}

TEST_CASE("a chapter ends at the first paragraph boundary at or after the target size")
{
    Recorder sink;
    TxtSplitter splitter(&sink);
    const std::string paragraph(1000, 'x');
    std::string text;
    for (int i = 0; i < 120; ++i) {          // 120 KB of text
        text += paragraph + "\n";
    }
    splitter.add(text.data(), text.size());
    CHECK(splitter.finish());
    // 51 paragraphs reach 50 KB (51,000 >= 51,200 is false, so 52), then 52 again, then the rest.
    REQUIRE(sink.chapters.size() == 3);
    CHECK(sink.chapters[0].chars == 52000);
    CHECK(sink.chapters[1].chars == 52000);
    CHECK(sink.chapters[2].chars == 16000);
    CHECK(splitter.chapters() == 3);
    CHECK(splitter.status() == kSplitOk);
    // Every chapter is made of whole paragraphs.
    for (std::size_t i = 0; i < sink.chapters.size(); ++i) {
        const std::string &f = sink.chapters[i].fragment;
        CHECK(f.compare(0, 3, "<p>") == 0);
        CHECK(f.compare(f.size() - 5, 5, "</p>\n") == 0);
    }
}

TEST_CASE("a very long line is cut after a space, else at a character boundary")
{
    // With spaces: cut at the first space after the soft limit.
    std::string words;
    while (words.size() < kTxtParagraphSoftBytes + 100) {
        words += "word ";
    }
    Recorder spaced;
    TxtSplitter a(&spaced);
    a.add(words.data(), words.size());
    a.finish();
    CHECK(a.paragraphs() == 2);

    // Without spaces, in multi-byte characters: never cut inside a character.
    std::string solid;
    while (solid.size() < kTxtParagraphHardBytes * 2 + 10) {
        solid += "\xE1\xBB\x87";   // 3 bytes
    }
    Recorder sink;
    TxtSplitter b(&sink);
    b.add(solid.data(), solid.size());
    b.finish();
    CHECK(b.paragraphs() >= 3);
    std::string all;
    for (std::size_t i = 0; i < sink.chapters.size(); ++i) {
        all += sink.chapters[i].fragment;
    }
    // Removing the markup gives back the same characters: nothing lost, nothing split.
    std::string stripped;
    for (std::size_t pos = 0; pos < all.size();) {
        if (all.compare(pos, 3, "<p>") == 0) {
            pos += 3;
        } else if (all.compare(pos, 5, "</p>\n") == 0) {
            pos += 5;
        } else {
            stripped += all[pos++];
        }
    }
    CHECK(stripped == solid);
}

TEST_CASE("a sink that refuses stops the splitter")
{
    Recorder sink(0);
    TxtSplitter splitter(&sink);
    const std::string big(kTxtChapterTargetBytes + 10, 'a');
    const std::string text = big + "\nmore\n";
    CHECK_FALSE(splitter.add(text.data(), text.size()));
    CHECK(splitter.status() == kSplitSinkStopped);
    CHECK_FALSE(splitter.add("x", 1));
    CHECK_FALSE(splitter.finish());

    Recorder late(0);
    TxtSplitter second(&late);
    second.add("short\n", 6);
    CHECK_FALSE(second.finish());           // the last chapter is refused
    CHECK(second.status() == kSplitSinkStopped);
}

TEST_CASE("more chapters than the limit stop the splitter")
{
    Recorder sink;
    TxtSplitter splitter(&sink);
    // Four lines of 12,800 bytes (below the paragraph limit) are exactly one chapter.
    const std::string line(12800, 'a');
    const std::string lines = line + "\n" + line + "\n" + line + "\n" + line + "\n";
    bool stopped = false;
    for (std::size_t i = 0; i < kMaxTxtChapters + 2 && !stopped; ++i) {
        stopped = !splitter.add(lines.data(), lines.size());
    }
    CHECK(stopped);
    CHECK(splitter.status() == kSplitTooManyChapters);
    CHECK(sink.chapters.size() == kMaxTxtChapters);
    CHECK_FALSE(splitter.finish());
}

TEST_CASE("chapter keys are stable and padded")
{
    CHECK(txtChapterHref(0) == "part-0001");
    CHECK(txtChapterHref(41) == "part-0042");
    CHECK(txtChapterHref(1999) == "part-2000");
    CHECK(txtChapterHref(12344) == "part-12345");
}

#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/paginator.h"
#include "core/textlayout.h"
#include "core/textshaping.h"

using namespace berryreader::core;

namespace {

class MockBidiAnalyzer : public IBidiAnalyzer
{
public:
    bool forceFail;
    bool splitRtlWord;

    MockBidiAnalyzer() : forceFail(false), splitRtlWord(false) {}

    bool analyze(const std::string &utf8, TextDirection base, std::vector<ScriptRun> *runs)
    {
        (void)base;
        runs->clear();
        if (forceFail) {
            return false;
        }
        if (utf8.empty()) {
            return true;
        }
        if (splitRtlWord) {
            const std::size_t pos = utf8.find("RTL");
            if (pos != std::string::npos) {
                if (pos > 0) {
                    runs->push_back(ScriptRun(0, pos, scriptTag("Latn"), 0));
                }
                runs->push_back(ScriptRun(pos, 3, scriptTag("Arab"), 1));
                if (pos + 3 < utf8.size()) {
                    runs->push_back(ScriptRun(pos + 3, utf8.size() - (pos + 3),
                                              scriptTag("Latn"), 0));
                }
                return true;
            }
        }
        runs->push_back(ScriptRun(0, utf8.size(), scriptTag("Latn"), 0));
        return true;
    }
};

class MockLineBreaker : public ILineBreakAnalyzer
{
public:
    bool forceFail;
    MockLineBreaker() : forceFail(false) {}

    bool findBreaks(const std::string &utf8, std::vector<LineBreak> *breaks)
    {
        breaks->clear();
        if (forceFail) {
            return false;
        }
        for (std::size_t i = 0; i < utf8.size();) {
            std::size_t next = nextClusterBoundary(utf8, i);
            if (next <= i) next = i + 1;
            if (utf8[i] == '\n') {
                breaks->push_back(LineBreak(next, true));
            } else if (utf8[i] == ' ') {
                breaks->push_back(LineBreak(next, false));
            }
            i = next;
        }
        if (breaks->empty() || breaks->back().offset != utf8.size()) {
            breaks->push_back(LineBreak(utf8.size(), true));
        }
        return true;
    }
};

class MockShaper : public ITextShaper
{
public:
    bool forceFail;
    MockShaper() : forceFail(false) {}

    bool shape(const std::string &utf8, const ScriptRun &run,
               const ShapeRequest &request, ShapedRun *out)
    {
        if (forceFail) {
            return false;
        }
        out->source = run;
        out->fontIndex = 0;
        out->glyphs.clear();
        const int advancePx = request.pixelSize > 0 ? (request.pixelSize / 2) : 10;
        std::size_t pos = run.start;
        const std::size_t end = run.start + run.length;
        while (pos < end && pos < utf8.size()) {
            const std::size_t cur = pos;
            unsigned long cp = 0;
            decodeUtf8(utf8, &pos, &cp);
            if (isClusterExtender(cp)) {
                continue;
            }
            ShapedGlyph g;
            g.glyphId = cp;
            g.cluster = cur;
            g.xAdvance = static_cast<long>(advancePx) * 64L;
            out->glyphs.push_back(g);
        }
        return true;
    }
};

} // namespace

TEST_CASE("themeColorsFor resolves papers, legacy theme ids and defaults to classic")
{
    const ThemeColors classic = themeColorsFor("classic");
    const ThemeColors warm = themeColorsFor("warm");
    const ThemeColors white = themeColorsFor("white");
    const ThemeColors night = themeColorsFor("night");
    const ThemeColors unknown = themeColorsFor("neon");

    CHECK(classic.background != white.background);
    CHECK(night.background != white.background);
    CHECK(warm.background != classic.background);
    CHECK(unknown.background == classic.background);
    CHECK(unknown.foreground == classic.foreground);

    // The colours the dev gave: background / text.
    CHECK(night.background == RenderColor(0x24, 0x27, 0x26));
    CHECK(night.foreground == RenderColor(0xDA, 0xD9, 0xD1));
    CHECK(classic.background == RenderColor(0xEA, 0xE7, 0xDF));
    CHECK(classic.foreground == RenderColor(0x29, 0x2B, 0x29));
    CHECK(warm.background == RenderColor(0xEF, 0xE4, 0xCD));
    CHECK(warm.foreground == RenderColor(0x35, 0x2F, 0x26));
    CHECK(white.background == RenderColor(0xFA, 0xFA, 0xFA));
    CHECK(white.foreground == RenderColor(0x20, 0x20, 0x20));

    // Legacy theme ids still resolve: sepia -> warm, light -> white, dark -> night.
    CHECK(themeColorsFor("sepia").background == warm.background);
    CHECK(themeColorsFor("light").background == white.background);
    CHECK(themeColorsFor("dark").background == night.background);
}

TEST_CASE("themeColorsFor draws a readable custom pair and falls back to classic otherwise")
{
    const ThemeColors custom = themeColorsFor("custom", "bg=#F6EBD3;fg=#1C1C1C");
    CHECK(custom.background == RenderColor(0xF6, 0xEB, 0xD3));
    CHECK(custom.foreground == RenderColor(0x1C, 0x1C, 0x1C));
    CHECK(custom.accent == custom.foreground);
    // The custom text is read only for paper "custom".
    CHECK(themeColorsFor("night", "bg=#F6EBD3;fg=#1C1C1C").background == RenderColor(0x24, 0x27, 0x26));
    CHECK(themeColorsFor("custom", "").background == themeColorsFor("classic").background);
    CHECK(themeColorsFor("custom", "bg=#FFFFFF;fg=#FEFEFE").background ==
          themeColorsFor("classic").background);
}

TEST_CASE("layoutConfigKey tracks geometry and excludes paper colors")
{
    ReaderStyle s1;
    s1.fontSize = 20;
    s1.lineHeightPct = 155;
    s1.marginPx = 20;
    s1.align = "book";
    s1.paper = "warm";

    ReaderStyle s2 = s1;
    s2.paper = "night";
    CHECK(layoutConfigKey("literata", s1, 600, 800) ==
          layoutConfigKey("literata", s2, 600, 800));
    s2.paper = "custom";
    s2.paperCustom = "bg=#F6EBD3;fg=#1C1C1C";
    CHECK(layoutConfigKey("literata", s1, 600, 800) ==
          layoutConfigKey("literata", s2, 600, 800));

    ReaderStyle s3 = s1;
    s3.fontSize = 24;
    CHECK(layoutConfigKey("literata", s1, 600, 800) !=
          layoutConfigKey("literata", s3, 600, 800));
    CHECK(layoutConfigKey("literata", s1, 600, 800) !=
          layoutConfigKey("noto-sans", s1, 600, 800));
    CHECK(layoutConfigKey("literata", s1, 600, 800) !=
          layoutConfigKey("literata", s1, 800, 600));

    // Paragraph spacing and first-line indent change the geometry, so they change the key.
    ReaderStyle s4 = s1;
    s4.paragraphSpacing = "open";
    CHECK(layoutConfigKey("literata", s1, 600, 800) != layoutConfigKey("literata", s4, 600, 800));
    ReaderStyle s5 = s1;
    s5.firstLineIndent = "1em";
    CHECK(layoutConfigKey("literata", s1, 600, 800) != layoutConfigKey("literata", s5, 600, 800));
    CHECK(layoutConfigKey("literata", s4, 600, 800) != layoutConfigKey("literata", s5, 600, 800));
}

TEST_CASE("the layout version is 2 and is part of the key")
{
    CHECK(kLayoutVersion == 2);
    const ReaderStyle style;
    const LayoutConfig cfg = makeLayoutConfig("literata", style, 600, 800);
    CHECK(cfg.layoutVersion == 2);
    CHECK(cfg.paragraphSpacing == "normal");
    CHECK(cfg.firstLineIndent == "book");
    const std::string key = layoutConfigKey("literata", style, 600, 800);
    CHECK(key.compare(0, 4, "lk1-") == 0);
}

TEST_CASE("TextLayout wraps paragraphs, keeps continuation invariants, and never drops codepoints")
{
    MockBidiAnalyzer bidi;
    MockLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);
    layout.setLanguage("vi");

    std::vector<BbifStyleEntry> styles(2);
    styles[0].styleId = 0;
    styles[0].textIndentEm100 = 150;
    styles[0].marginTopEm100 = 80;
    styles[0].marginBottomEm100 = 80;
    styles[1].styleId = 1;
    styles[1].fontWeight = 1;
    styles[1].fontStyle = 1;
    styles[1].textDecoration = 2;

    BbifBlockData b1;
    b1.blockId = 0;
    b1.chapterIndex = 0;
    b1.type = kBbifBlockParagraph;
    b1.text = "Tiếng Việt mẫu đầu tiên tiếp nối qua ranh giới";
    b1.codepointCount = static_cast<unsigned long>(codepointCount(b1.text));
    BbifInlineRun linkRun;
    linkRun.byteOffset = 0;
    linkRun.byteLength = 5;
    linkRun.styleId = 1;
    linkRun.flags = kInlineLink;
    b1.inlineRuns.push_back(linkRun);

    BbifBlockData b2;
    b2.blockId = 1;
    b2.chapterIndex = 0;
    b2.type = kBbifBlockParagraph;
    b2.flags = kBlockContinuation;
    b2.text = "phần hai không thụt đầu dòng.";
    b2.codepointCount = static_cast<unsigned long>(codepointCount(b2.text));

    std::vector<BbifBlockData> raw;
    raw.push_back(b1);
    raw.push_back(b2);
    std::vector<unsigned long> chunkIds;
    chunkIds.push_back(0);
    chunkIds.push_back(1);
    std::vector<unsigned long> cumCps;
    cumCps.push_back(0);
    cumCps.push_back(b1.codepointCount);

    ReaderStyle style;
    style.fontSize = 20;
    style.marginPx = 20;
    style.align = "justify";
    const LayoutConfig cfg = makeLayoutConfig("literata", style, 220, 400);

    std::vector<LayoutBlock> out;
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, cfg, &out));
    REQUIRE(out.size() == 2);

    // Block 1 precedes a continuation block -> bottom margin suppressed; Block 2 -> top margin 0.
    CHECK(out[0].marginBottomPx == 0);
    CHECK(out[1].marginTopPx == 0);
    CHECK(out[0].lines.size() >= 2);

    unsigned long sum1 = 0;
    for (std::size_t i = 0; i < out[0].lines.size(); ++i) {
        CHECK(out[0].lines[i].startCodepoint == sum1);
        sum1 += out[0].lines[i].codepointCount;
    }
    CHECK(sum1 == b1.codepointCount);

    unsigned long sum2 = 0;
    for (std::size_t i = 0; i < out[1].lines.size(); ++i) {
        CHECK(out[1].lines[i].startCodepoint == sum2);
        sum2 += out[1].lines[i].codepointCount;
    }
    CHECK(sum2 == b2.codepointCount);
    CHECK(out[0].lines[0].runs[0].isLink);
    CHECK(out[0].lines[0].runs[0].bold);
    CHECK(out[0].lines[0].runs[0].italic);
}

TEST_CASE("TextLayout handles headings, lists, rules, images, RTL, fallback analyzers, and subdivision")
{
    MockBidiAnalyzer bidi;
    bidi.splitRtlWord = true;
    MockLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);

    std::vector<LayoutResourceSize> res;
    res.push_back(LayoutResourceSize(3, 1000, 500));
    layout.setResourceSizes(res);

    std::vector<BbifStyleEntry> styles(1);
    styles[0].textAlign = kBbifAlignCenter;

    ReaderStyle rs;
    rs.fontSize = 20;
    rs.marginPx = 10;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 220, 300);

    BbifBlockData heading;
    heading.blockId = 1;
    heading.type = kBbifBlockHeading1;
    heading.text = "Hello RTL world";
    heading.codepointCount = static_cast<unsigned long>(codepointCount(heading.text));
    LayoutBlock outHeading;
    REQUIRE(layout.layoutBlock(heading, styles, cfg, false, false, 0, 0, &outHeading));
    CHECK(outHeading.lines.size() >= 1);
    CHECK(outHeading.lines[0].runs.size() >= 3);

    BbifBlockData list;
    list.blockId = 2;
    list.type = kBbifBlockListItem;
    list.text = "Bullet item";
    list.codepointCount = 11;
    LayoutBlock outList;
    REQUIRE(layout.layoutBlock(list, styles, cfg, false, false, 0, 0, &outList));
    CHECK(outList.lines[0].hasBullet);

    BbifBlockData rule;
    rule.blockId = 3;
    rule.type = kBbifBlockHorizontalRule;
    LayoutBlock outRule;
    REQUIRE(layout.layoutBlock(rule, styles, cfg, false, false, 0, 0, &outRule));
    CHECK(outRule.lines.size() == 1);
    CHECK(outRule.lines[0].isRule);

    BbifBlockData img;
    img.blockId = 4;
    img.type = kBbifBlockImage;
    img.resourceId = 3;
    LayoutBlock outImg;
    REQUIRE(layout.layoutBlock(img, styles, cfg, false, false, 0, 0, &outImg));
    CHECK(outImg.lines.size() == 1);
    CHECK(outImg.lines[0].isImage);
    CHECK(outImg.lines[0].imageWidthPx == 200);
    CHECK(outImg.lines[0].imageHeightPx == 100);

    // Subdividing oversized block (> 8192 bytes) + unbreakable long token + analyzer fallback.
    bidi.forceFail = true;
    breaker.forceFail = true;
    BbifBlockData huge;
    huge.blockId = 5;
    huge.type = kBbifBlockParagraph;
    huge.text = std::string(9000, 'a');
    huge.codepointCount = 9000;
    LayoutBlock outHuge;
    REQUIRE(layout.layoutBlock(huge, styles, cfg, false, false, 0, 0, &outHuge));
    unsigned long hugeCp = 0;
    for (std::size_t i = 0; i < outHuge.lines.size(); ++i) {
        hugeCp += outHuge.lines[i].codepointCount;
    }
    CHECK(hugeCp == 9000);

    // Shaper failure propagates cleanly.
    shaper.forceFail = true;
    LayoutBlock outFail;
    CHECK_FALSE(layout.layoutBlock(list, styles, cfg, false, false, 0, 0, &outFail));
}

namespace {

class ShortBreaksLineBreaker : public ILineBreakAnalyzer
{
public:
    std::vector<LineBreak> fixedBreaks;

    bool findBreaks(const std::string &utf8, std::vector<LineBreak> *breaks)
    {
        (void)utf8;
        *breaks = fixedBreaks;
        return true;
    }
};

} // namespace

TEST_CASE("TextLayout guards against short line-break lists without OOB read or text loss")
{
    MockBidiAnalyzer bidi;
    ShortBreaksLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);

    std::vector<BbifStyleEntry> styles(1);
    ReaderStyle rs;
    rs.fontSize = 20;
    rs.marginPx = 10;
    const LayoutConfig cfg = makeLayoutConfig("literata", rs, 140, 300);

    // Case 1: analyzer returns a single break before text.size() (breaks.back().offset < rangeEnd).
    breaker.fixedBreaks.clear();
    breaker.fixedBreaks.push_back(LineBreak(5, false));

    BbifBlockData blk;
    blk.blockId = 1;
    blk.type = kBbifBlockParagraph;
    blk.text = "Hello world without trailing break";
    blk.codepointCount = static_cast<unsigned long>(codepointCount(blk.text));

    LayoutBlock out;
    REQUIRE(layout.layoutBlock(blk, styles, cfg, false, false, 0, 0, &out));
    REQUIRE(!out.lines.empty());
    unsigned long sumCp = 0;
    for (std::size_t i = 0; i < out.lines.size(); ++i) {
        CHECK(out.lines[i].startCodepoint == sumCp);
        sumCp += out.lines[i].codepointCount;
    }
    CHECK(sumCp == blk.codepointCount);

    // Case 2: unbreakable prefix causes lineStart to advance past the only break offset.
    breaker.fixedBreaks.clear();
    breaker.fixedBreaks.push_back(LineBreak(2, false));
    blk.text = "ABCDEFGHIJKLMNOPQRST";
    blk.codepointCount = 20;
    REQUIRE(layout.layoutBlock(blk, styles, cfg, false, false, 0, 0, &out));
    sumCp = 0;
    for (std::size_t i = 0; i < out.lines.size(); ++i) {
        CHECK(out.lines[i].startCodepoint == sumCp);
        sumCp += out.lines[i].codepointCount;
    }
    CHECK(sumCp == 20);
}

namespace {

/** Cancels after `limit` polls (a speculative preload yielding to a visible page). */
struct CancelAfter {
    int polls;
    int limit;
};

bool cancelAfterPolls(void *context)
{
    CancelAfter *c = static_cast<CancelAfter *>(context);
    ++c->polls;
    return c->polls > c->limit;
}

} // namespace

TEST_CASE("TextLayout cancel check stops a chunk window between blocks and clears the output")
{
    MockBidiAnalyzer bidi;
    MockLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);
    std::vector<BbifStyleEntry> styles(1);

    std::vector<BbifBlockData> raw;
    std::vector<unsigned long> chunkIds;
    std::vector<unsigned long> cumCps;
    for (unsigned long i = 0; i < 4; ++i) {
        BbifBlockData blk;
        blk.blockId = i;
        blk.type = kBbifBlockParagraph;
        blk.text = "mot hai ba bon nam sau bay tam";
        blk.codepointCount = static_cast<unsigned long>(codepointCount(blk.text));
        raw.push_back(blk);
        chunkIds.push_back(0);
        cumCps.push_back(i * blk.codepointCount);
    }
    ReaderStyle style;
    const LayoutConfig cfg = makeLayoutConfig("literata", style, 300, 400);

    std::vector<LayoutBlock> out;
    // Without a poll the whole window is laid out.
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, cfg, &out));
    CHECK(out.size() == 4);

    // A poll that never cancels changes nothing; it is called once per block.
    CancelAfter never = {0, 1000};
    layout.setCancelCheck(&cancelAfterPolls, &never);
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, cfg, &out));
    CHECK(out.size() == 4);
    CHECK(never.polls == 4);

    // Cancelling after two blocks stops the layout and leaves no partial output.
    CancelAfter two = {0, 2};
    layout.setCancelCheck(&cancelAfterPolls, &two);
    CHECK_FALSE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, cfg, &out));
    CHECK(out.empty());
    CHECK(two.polls == 3);

    // Removing the poll restores the normal behaviour.
    layout.setCancelCheck(0, 0);
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, cfg, &out));
    CHECK(out.size() == 4);
}

namespace {

/** Two paragraphs (not continuations) laid out in one chunk window with the given style. */
void layoutTwoParagraphs(const ReaderStyle &style, const std::vector<BbifStyleEntry> &styles,
                         LayoutConfig *cfgOut, std::vector<LayoutBlock> *out)
{
    MockBidiAnalyzer bidi;
    MockLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);
    layout.setLanguage("en");

    std::vector<BbifBlockData> raw;
    std::vector<unsigned long> chunkIds;
    std::vector<unsigned long> cumCps;
    unsigned long cum = 0;
    for (unsigned long i = 0; i < 2; ++i) {
        BbifBlockData b;
        b.blockId = i;
        b.chapterIndex = 0;
        b.type = kBbifBlockParagraph;
        b.text = i == 0 ? "First short paragraph." : "Second short paragraph.";
        b.codepointCount = static_cast<unsigned long>(codepointCount(b.text));
        raw.push_back(b);
        chunkIds.push_back(0);
        cumCps.push_back(cum);
        cum += b.codepointCount;
    }
    *cfgOut = makeLayoutConfig("literata", style, 600, 400);
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, styles, *cfgOut, out));
    REQUIRE(out->size() == 2);
}

/** Vertical space between the last line of block 0 and the first line of block 1 on one page. */
int visibleGap(const LayoutConfig &cfg, const std::vector<LayoutBlock> &blocks)
{
    Paginator paginator;
    std::vector<PageSlice> pages;
    REQUIRE(paginator.buildPages(blocks, cfg, &pages));
    REQUIRE(pages.size() == 1);
    const PageSlice &page = pages[0];
    REQUIRE(page.lines.size() == 2);
    const LayoutLine &first = blocks[page.lines[0].blockIdx].lines[page.lines[0].lineIdx];
    return page.lines[1].drawY - page.lines[0].drawY - first.heightPx;
}

std::vector<BbifStyleEntry> cssStyle()
{
    std::vector<BbifStyleEntry> styles(1);
    styles[0].styleId = 0;
    styles[0].textIndentEm100 = 150;   // book CSS: 1.5em indent
    styles[0].marginTopEm100 = 80;     // book CSS: 0.8em gaps
    styles[0].marginBottomEm100 = 80;
    return styles;
}

} // namespace

TEST_CASE("paragraph spacing: normal keeps the book gaps, compact and open are 25% and 100% of the font size")
{
    ReaderStyle style;
    style.fontSize = 20;
    LayoutConfig cfg;
    std::vector<LayoutBlock> out;

    // No CSS: today's default gap is font/2 = 10 px, and "normal" must equal it.
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(out[0].marginBottomPx == 10);
    CHECK(visibleGap(cfg, out) == 10);

    style.paragraphSpacing = "compact";
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(out[0].marginBottomPx == 5);
    CHECK(out[1].marginTopPx == 5);
    CHECK(visibleGap(cfg, out) == 5);

    style.paragraphSpacing = "open";
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(visibleGap(cfg, out) == 20);

    style.fontSize = 30;
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(visibleGap(cfg, out) == 30);
}

TEST_CASE("paragraph spacing compact and open override the book CSS, normal honours it")
{
    ReaderStyle style;
    style.fontSize = 20;
    LayoutConfig cfg;
    std::vector<LayoutBlock> out;

    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(visibleGap(cfg, out) == 16);  // 0.8em of 20 px from the book

    style.paragraphSpacing = "compact";
    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(visibleGap(cfg, out) == 5);

    style.paragraphSpacing = "open";
    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(visibleGap(cfg, out) == 20);
}

TEST_CASE("first-line indent: book keeps the CSS, the other values override it")
{
    ReaderStyle style;
    style.fontSize = 20;
    LayoutConfig cfg;
    std::vector<LayoutBlock> out;

    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(out[0].lines[0].xOffsetPx == 30);  // 1.5em of 20 px from the book
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(out[0].lines[0].xOffsetPx == 0);   // no CSS, "book": no indent

    style.firstLineIndent = "none";
    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(out[0].lines[0].xOffsetPx == 0);
    CHECK(out[1].lines[0].xOffsetPx == 0);

    style.firstLineIndent = "1em";
    layoutTwoParagraphs(style, cssStyle(), &cfg, &out);
    CHECK(out[0].lines[0].xOffsetPx == 20);
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(out[1].lines[0].xOffsetPx == 20);

    style.firstLineIndent = "1.5em";
    layoutTwoParagraphs(style, std::vector<BbifStyleEntry>(), &cfg, &out);
    CHECK(out[0].lines[0].xOffsetPx == 30);
}

TEST_CASE("headings and continuation blocks keep their own rules under user paragraph settings")
{
    MockBidiAnalyzer bidi;
    MockLineBreaker breaker;
    MockShaper shaper;
    TextLayout layout(&bidi, &breaker, &shaper);
    layout.setLanguage("en");

    BbifBlockData heading;
    heading.blockId = 0;
    heading.type = kBbifBlockHeading2;
    heading.text = "A heading";
    heading.codepointCount = static_cast<unsigned long>(codepointCount(heading.text));
    BbifBlockData first;
    first.blockId = 1;
    first.type = kBbifBlockParagraph;
    first.text = "Opening paragraph.";
    first.codepointCount = static_cast<unsigned long>(codepointCount(first.text));
    BbifBlockData cont;
    cont.blockId = 2;
    cont.type = kBbifBlockParagraph;
    cont.flags = kBlockContinuation;
    cont.text = "continued text.";
    cont.codepointCount = static_cast<unsigned long>(codepointCount(cont.text));

    std::vector<BbifBlockData> raw;
    raw.push_back(heading);
    raw.push_back(first);
    raw.push_back(cont);
    std::vector<unsigned long> chunkIds(3, 0UL);
    std::vector<unsigned long> cumCps;
    cumCps.push_back(0);
    cumCps.push_back(heading.codepointCount);
    cumCps.push_back(heading.codepointCount + first.codepointCount);

    ReaderStyle style;
    style.fontSize = 20;
    style.paragraphSpacing = "open";
    style.firstLineIndent = "1em";
    const LayoutConfig cfg = makeLayoutConfig("literata", style, 600, 400);
    std::vector<LayoutBlock> out;
    REQUIRE(layout.layoutChunkWindow(raw, chunkIds, cumCps, std::vector<BbifStyleEntry>(), cfg, &out));
    REQUIRE(out.size() == 3);

    CHECK(out[0].lines[0].xOffsetPx == 0);        // heading: no user indent
    CHECK(out[0].marginBottomPx == 10);           // heading: its own font/2 bottom margin
    CHECK(out[1].lines[0].xOffsetPx == 20);       // body paragraph: user indent
    CHECK(out[1].marginTopPx == 20);              // body paragraph: user gap
    CHECK(out[1].marginBottomPx == 0);            // before a continuation: suppressed
    CHECK(out[2].marginTopPx == 0);               // continuation: no top gap
    CHECK(out[2].lines[0].xOffsetPx == 0);        // continuation: never indented
}

TEST_CASE("paper never reaches the layout config")
{
    ReaderStyle a;
    a.paper = "warm";
    ReaderStyle b = a;
    b.paper = "night";
    const LayoutConfig ca = makeLayoutConfig("literata", a, 600, 800);
    const LayoutConfig cb = makeLayoutConfig("literata", b, 600, 800);
    CHECK(ca.fontSize == cb.fontSize);
    CHECK(ca.paragraphSpacing == cb.paragraphSpacing);
    CHECK(ca.firstLineIndent == cb.firstLineIndent);
    CHECK(layoutConfigKey("literata", a, 600, 800) == layoutConfigKey("literata", b, 600, 800));
}

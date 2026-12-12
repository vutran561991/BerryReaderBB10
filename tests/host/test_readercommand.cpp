#include "doctest.h"

#include "core/readercommand.h"

using namespace berryreader::core;

TEST_CASE("default style matches the built-in sample")
{
    const ReaderStyle s;
    CHECK(s.fontSize == 20);
    CHECK(s.paper == "classic");
    CHECK(s.paperCustom.empty());
    CHECK(s.lineHeightPct == 155);
    CHECK(s.marginPx == 20);
    CHECK(s.align == "book");
    CHECK(s.paragraphSpacing == "normal");
    CHECK(s.firstLineIndent == "book");
    CHECK_FALSE(s.paged);
}

TEST_CASE("clampReaderStyle forces every field into range")
{
    ReaderStyle s;
    s.fontSize = 500;
    s.lineHeightPct = 5;
    s.marginPx = -3;
    s.paper = "red\"});alert(1);({";
    s.align = "center\"});alert(1);({";
    s.paragraphSpacing = "huge";
    s.firstLineIndent = "3em";
    const ReaderStyle c = clampReaderStyle(s);
    CHECK(c.fontSize == kReaderMaxFont);
    CHECK(c.lineHeightPct == 100);
    CHECK(c.marginPx == 0);
    CHECK(c.paper == "classic");
    CHECK(c.align == "book");
    CHECK(c.paragraphSpacing == "normal");
    CHECK(c.firstLineIndent == "book");

    s.fontSize = 1;
    s.lineHeightPct = 999;
    s.marginPx = 999;
    s.paper = "night";
    s.align = "justify";
    s.paragraphSpacing = "open";
    s.firstLineIndent = "1.5em";
    const ReaderStyle d = clampReaderStyle(s);
    CHECK(d.fontSize == kReaderMinFont);
    CHECK(d.lineHeightPct == 250);
    CHECK(d.marginPx == 80);
    CHECK(d.paper == "night");
    CHECK(d.align == "justify");
    CHECK(d.paragraphSpacing == "open");
    CHECK(d.firstLineIndent == "1.5em");
    CHECK(clampReaderStyle(ReaderStyle()).paper == "classic");

    const char *const spacings[] = {"compact", "normal", "open"};
    for (int i = 0; i < 3; ++i) {
        ReaderStyle e;
        e.paragraphSpacing = spacings[i];
        CHECK(clampReaderStyle(e).paragraphSpacing == spacings[i]);
    }
    const char *const indents[] = {"book", "none", "1em", "1.5em"};
    for (int i = 0; i < 4; ++i) {
        ReaderStyle e;
        e.firstLineIndent = indents[i];
        CHECK(clampReaderStyle(e).firstLineIndent == indents[i]);
    }
}

TEST_CASE("clampReaderStyle maps legacy theme ids and every paper id")
{
    const char *const from[] = {"classic", "warm", "white", "night", "sepia", "light", "dark", "", "neon"};
    const char *const to[] = {"classic", "warm", "white", "night", "warm", "white", "night", "classic", "classic"};
    for (int i = 0; i < 9; ++i) {
        ReaderStyle s;
        s.paper = from[i];
        CHECK(clampReaderStyle(s).paper == to[i]);
    }
}

TEST_CASE("clampReaderStyle keeps a readable custom pair and drops a bad one")
{
    ReaderStyle s;
    s.paper = "custom";
    s.paperCustom = "bg=#f6ebd3;fg=#1c1c1c";
    ReaderStyle c = clampReaderStyle(s);
    CHECK(c.paper == "custom");
    CHECK(c.paperCustom == "bg=#F6EBD3;fg=#1C1C1C");  // canonical form

    // Another paper keeps the pair so choosing Custom again finds it.
    s.paper = "night";
    c = clampReaderStyle(s);
    CHECK(c.paper == "night");
    CHECK(c.paperCustom == "bg=#F6EBD3;fg=#1C1C1C");

    // Malformed, missing or unreadable (below 4.5:1): the pair is dropped and Custom becomes Classic.
    const char *const bad[] = {"", "bg=#F6EBD3", "bg=#FFFFFF;fg=#FEFEFE", "bg=red;fg=blue"};
    for (int i = 0; i < 4; ++i) {
        ReaderStyle e;
        e.paper = "custom";
        e.paperCustom = bad[i];
        const ReaderStyle r = clampReaderStyle(e);
        CHECK(r.paper == "classic");
        CHECK(r.paperCustom.empty());
    }
}

TEST_CASE("FNV-1a 64 matches the reference vectors")
{
    CHECK(fnv1a64Hex("") == "cbf29ce484222325");
    CHECK(fnv1a64Hex("a") == "af63dc4c8601ec8c");
    CHECK(fnv1a64Hex("foobar") == "85944171f73967e8");
}

TEST_CASE("fontConfigKey changes with every layout input and ignores paper and mode")
{
    const ReaderStyle base;
    const std::string key = fontConfigKey("literata", base);
    CHECK(key.size() == 20);
    CHECK(key.compare(0, 4, "fk2-") == 0);
    CHECK(fontConfigKey("literata", base) == key);
    CHECK(fontConfigKey("noto-sans", base) != key);
    ReaderStyle s = base;
    s.fontSize = 22;
    CHECK(fontConfigKey("literata", s) != key);
    s = base;
    s.lineHeightPct = 175;
    CHECK(fontConfigKey("literata", s) != key);
    s = base;
    s.marginPx = 30;
    CHECK(fontConfigKey("literata", s) != key);
    s = base;
    s.align = "justify";
    CHECK(fontConfigKey("literata", s) != key);
    s = base;
    s.paragraphSpacing = "open";
    CHECK(fontConfigKey("literata", s) != key);
    s = base;
    s.paragraphSpacing = "compact";
    const std::string compactKey = fontConfigKey("literata", s);
    CHECK(compactKey != key);
    s.paragraphSpacing = "open";
    CHECK(fontConfigKey("literata", s) != compactKey);
    s = base;
    s.firstLineIndent = "none";
    CHECK(fontConfigKey("literata", s) != key);
    s.firstLineIndent = "1em";
    CHECK(fontConfigKey("literata", s) != key);
    // Paper, custom colours and mode are colour or mode only.
    s = base;
    s.paper = "night";
    s.paged = true;
    CHECK(fontConfigKey("literata", s) == key);
    s.paper = "custom";
    s.paperCustom = "bg=#F6EBD3;fg=#1C1C1C";
    CHECK(fontConfigKey("literata", s) == key);
    // Clamped first: out-of-range values give the key of the clamped style.
    s = base;
    s.fontSize = 999;
    ReaderStyle max = base;
    max.fontSize = kReaderMaxFont;
    CHECK(fontConfigKey("literata", s) == fontConfigKey("literata", max));
    s = base;
    s.paragraphSpacing = "bogus";
    CHECK(fontConfigKey("literata", s) == key);
}

TEST_CASE("readerStyleFromText reads stored values and keeps defaults for damaged ones")
{
    ReaderStyle s = readerStyleFromText("24", "175", "30", "justify", "dark");
    CHECK(s.fontSize == 24);
    CHECK(s.lineHeightPct == 175);
    CHECK(s.marginPx == 30);
    CHECK(s.align == "justify");
    CHECK(s.paper == "night");  // legacy theme id
    CHECK(s.paragraphSpacing == "normal");
    CHECK(s.firstLineIndent == "book");
    CHECK_FALSE(s.paged);

    s = readerStyleFromText("", "", "", "", "");
    CHECK(s.fontSize == 20);
    CHECK(s.lineHeightPct == 155);
    CHECK(s.marginPx == 20);
    CHECK(s.align == "book");
    CHECK(s.paper == "classic");

    s = readerStyleFromText("-5", "1e3", "12345", "center", "neon");
    CHECK(s.fontSize == 20);
    CHECK(s.lineHeightPct == 155);
    CHECK(s.marginPx == 20);
    CHECK(s.align == "book");
    CHECK(s.paper == "classic");

    s = readerStyleFromText("9999", "0", "0", "left", "light");
    CHECK(s.fontSize == kReaderMaxFont);
    CHECK(s.lineHeightPct == 100);
    CHECK(s.marginPx == 0);
    CHECK(s.align == "left");
    CHECK(s.paper == "white");

    s = readerStyleFromText("", "", "", "", "sepia");
    CHECK(s.paper == "warm");
}

TEST_CASE("readerStyleFromText reads the new keys and ignores damaged ones")
{
    ReaderStyle s = readerStyleFromText("20", "155", "20", "book", "custom", "open", "1.5em",
                                        "bg=#F6EBD3;fg=#1C1C1C");
    CHECK(s.paper == "custom");
    CHECK(s.paperCustom == "bg=#F6EBD3;fg=#1C1C1C");
    CHECK(s.paragraphSpacing == "open");
    CHECK(s.firstLineIndent == "1.5em");

    s = readerStyleFromText("20", "155", "20", "book", "custom", "wide", "2em", "nonsense");
    CHECK(s.paper == "classic");  // custom without a usable pair
    CHECK(s.paragraphSpacing == "normal");
    CHECK(s.firstLineIndent == "book");
    CHECK(s.paperCustom.empty());
}

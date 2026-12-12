#include "doctest.h"

#include <string>

#include "core/paper.h"

using namespace berryreader::core;

namespace {

unsigned long pack(const RenderColor &c)
{
    return (static_cast<unsigned long>(c.red) << 16) | (static_cast<unsigned long>(c.green) << 8)
         | static_cast<unsigned long>(c.blue);
}

RenderColor rgb(unsigned long value)
{
    return RenderColor(static_cast<unsigned char>((value >> 16) & 0xFF),
                       static_cast<unsigned char>((value >> 8) & 0xFF),
                       static_cast<unsigned char>(value & 0xFF));
}

const PaperId kBuiltIn[] = {kPaperClassic, kPaperWarm, kPaperWhite, kPaperNight};

} // namespace

TEST_CASE("the four palettes use the colours the dev gave")
{
    // Background and text were given; muted, accent and rule are the approved proposal.
    CHECK(pack(paperColors(kPaperNight).background) == 0x242726);
    CHECK(pack(paperColors(kPaperNight).foreground) == 0xDAD9D1);
    CHECK(pack(paperColors(kPaperClassic).background) == 0xEAE7DF);
    CHECK(pack(paperColors(kPaperClassic).foreground) == 0x292B29);
    CHECK(pack(paperColors(kPaperWarm).background) == 0xEFE4CD);
    CHECK(pack(paperColors(kPaperWarm).foreground) == 0x352F26);
    CHECK(pack(paperColors(kPaperWhite).background) == 0xFAFAFA);
    CHECK(pack(paperColors(kPaperWhite).foreground) == 0x202020);
    CHECK(paperColors(kPaperNight).foreground.alpha == 255);
}

TEST_CASE("every palette keeps text, muted text and links readable on its background")
{
    for (std::size_t i = 0; i < sizeof(kBuiltIn) / sizeof(kBuiltIn[0]); ++i) {
        const PaperId id = kBuiltIn[i];
        const PaperColors p = paperColors(id);
        INFO("paper " << paperIdName(id));
        const double fg = contrastRatio(p.background, p.foreground);
        const double muted = contrastRatio(p.background, p.muted);
        const double accent = contrastRatio(p.background, p.accent);
        const double rule = contrastRatio(p.background, p.rule);
        CAPTURE(fg);
        CAPTURE(muted);
        CAPTURE(accent);
        CAPTURE(rule);
        CHECK(fg >= kMinReadableContrast);
        CHECK(muted >= kMinReadableContrast);
        CHECK(accent >= kMinReadableContrast);
        CHECK(isReadable(p.background, p.foreground));
        // The rule is visible (not the background) but quieter than the muted text.
        CHECK(pack(p.rule) != pack(p.background));
        CHECK(rule > 1.0);
        CHECK(rule < muted);
        // Muted text is quieter than the text itself.
        CHECK(muted < fg);
    }
}

TEST_CASE("paper ids map to papers, legacy themes included, unknown ones to Classic")
{
    CHECK(paperFromStored("classic") == kPaperClassic);
    CHECK(paperFromStored("warm") == kPaperWarm);
    CHECK(paperFromStored("white") == kPaperWhite);
    CHECK(paperFromStored("night") == kPaperNight);
    CHECK(paperFromStored("custom") == kPaperCustom);
    CHECK(paperFromStored("sepia") == kPaperWarm);
    CHECK(paperFromStored("light") == kPaperWhite);
    CHECK(paperFromStored("dark") == kPaperNight);
    CHECK(paperFromStored("") == kPaperClassic);
    CHECK(paperFromStored("Night") == kPaperClassic);  // ids are case-sensitive
    CHECK(paperFromStored("purple") == kPaperClassic);

    const PaperId all[] = {kPaperClassic, kPaperWarm, kPaperWhite, kPaperNight, kPaperCustom};
    for (std::size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        CHECK(paperFromStored(paperIdName(all[i])) == all[i]);
    }
    CHECK(pack(paperColors(kPaperCustom).background) == pack(paperColors(kPaperClassic).background));
}

TEST_CASE("contrast ratio follows WCAG")
{
    CHECK(contrastRatio(rgb(0x000000), rgb(0xFFFFFF)) == doctest::Approx(21.0).epsilon(1e-6));
    CHECK(contrastRatio(rgb(0xFFFFFF), rgb(0xFFFFFF)) == doctest::Approx(1.0).epsilon(1e-9));
    CHECK(contrastRatio(rgb(0x123456), rgb(0x123456)) == doctest::Approx(1.0).epsilon(1e-9));
    CHECK(contrastRatio(rgb(0x336699), rgb(0xFFFFFF)) == contrastRatio(rgb(0xFFFFFF), rgb(0x336699)));
    // #767676 on white is the well-known 4.54:1 pair; #777777 is 4.48:1.
    CHECK(contrastRatio(rgb(0xFFFFFF), rgb(0x767676)) == doctest::Approx(4.54).epsilon(0.005));
    CHECK(isReadable(rgb(0xFFFFFF), rgb(0x767676)));
    CHECK_FALSE(isReadable(rgb(0xFFFFFF), rgb(0x777777)));
    // Dark channels use the linear branch of the sRGB curve.
    CHECK(contrastRatio(rgb(0x000000), rgb(0x0A0A0A)) > 1.0);
}

TEST_CASE("custom text is parsed strictly")
{
    RenderColor bg(1, 2, 3);
    RenderColor fg(4, 5, 6);
    REQUIRE(parseCustom("bg=#F1F4F6;fg=#1c1c1c", &bg, &fg));
    CHECK(pack(bg) == 0xF1F4F6);
    CHECK(pack(fg) == 0x1C1C1C);

    const char *bad[] = {
        "", "bg=#F1F4F6", "bg=#F1F4F6;fg=#1C1C1", "bg=#F1F4F6;fg=#1C1C1C ", " bg=#F1F4F6;fg=#1C1C1C",
        "bg=F1F4F6;fg=#1C1C1C", "bg=#F1F4F6;fg=1C1C1C", "bg=#F1F4F6,fg=#1C1C1C",
        "fg=#1C1C1C;bg=#F1F4F6", "BG=#F1F4F6;FG=#1C1C1C", "bg=#F1F4G6;fg=#1C1C1C",
        "bg=#F1F4F6;fg=#1C1C1G", "bg=#F1F4F6;xx=#1C1C1C", "xx=#F1F4F6;fg=#1C1C1C",
        "bg=#F1F4F6;fg=#1C1C1C;", "bg=#F1F4F6;fg=#1C1C1C1C"
    };
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        RenderColor keepBg(9, 9, 9);
        RenderColor keepFg(8, 8, 8);
        INFO("text: " << bad[i]);
        CHECK_FALSE(parseCustom(bad[i], &keepBg, &keepFg));
        CHECK(pack(keepBg) == 0x090909);  // untouched on failure
        CHECK(pack(keepFg) == 0x080808);
    }
}

TEST_CASE("custom text is written back in one fixed form")
{
    CHECK(formatCustom(rgb(0xF1F4F6), rgb(0x1C1C1C)) == "bg=#F1F4F6;fg=#1C1C1C");
    CHECK(formatCustom(rgb(0x00000A), rgb(0xABCDEF)) == "bg=#00000A;fg=#ABCDEF");
    RenderColor bg;
    RenderColor fg;
    REQUIRE(parseCustom(formatCustom(rgb(0x0A0B0C), rgb(0xF0E0D0)), &bg, &fg));
    CHECK(pack(bg) == 0x0A0B0C);
    CHECK(pack(fg) == 0xF0E0D0);
}

TEST_CASE("a derived custom paper mixes text into the background and keeps text as accent")
{
    // Black on white: muted = 72% black + 28% white = 28% of 255 = 71.4 -> 71, rule = 85% white.
    const PaperColors p = deriveCustom(rgb(0xFFFFFF), rgb(0x000000));
    CHECK(pack(p.background) == 0xFFFFFF);
    CHECK(pack(p.foreground) == 0x000000);
    CHECK(pack(p.accent) == 0x000000);
    CHECK(pack(p.muted) == 0x474747);   // 71 = 0x47
    CHECK(pack(p.rule) == 0xD9D9D9);    // 85% of 255 = 216.75 -> 217 = 0xD9
    CHECK(isReadable(p.background, p.muted));
    CHECK(pack(p.rule) != pack(p.background));
}

TEST_CASE("when the mixed muted colour is too faint, muted falls back to the text colour")
{
    // #767676 on white just passes (4.54), so 72% of it mixed with white would not.
    const PaperColors p = deriveCustom(rgb(0xFFFFFF), rgb(0x767676));
    CHECK(pack(p.muted) == 0x767676);
    CHECK(pack(p.accent) == 0x767676);
    CHECK(isReadable(p.background, p.muted));
}

TEST_CASE("the warmth and ink controls always give a readable pair")
{
    for (int warmth = 0; warmth <= 100; warmth += 5) {
        for (int ink = 0; ink <= 100; ink += 5) {
            RenderColor bg;
            RenderColor fg;
            const int used = customPaperFromControls(warmth, ink, &bg, &fg);
            CAPTURE(warmth);
            CAPTURE(ink);
            CHECK(used >= ink);
            CHECK(used <= 100);
            CHECK(isReadable(bg, fg));
        }
    }
}

TEST_CASE("the controls map to the documented end points and clamp")
{
    RenderColor bg;
    RenderColor fg;
    CHECK(customPaperFromControls(0, 0, &bg, &fg) == 0);
    CHECK(pack(bg) == 0xF1F4F6);
    CHECK(pack(fg) == 0x4A4D4A);
    CHECK(customPaperFromControls(100, 100, &bg, &fg) == 100);
    CHECK(pack(bg) == 0xF6EBD3);
    CHECK(pack(fg) == 0x1C1C1C);

    // Out-of-range values are clamped, not wrapped.
    CHECK(customPaperFromControls(-50, -9, &bg, &fg) == 0);
    CHECK(pack(bg) == 0xF1F4F6);
    CHECK(customPaperFromControls(900, 900, &bg, &fg) == 100);
    CHECK(pack(bg) == 0xF6EBD3);

    // Half way: each channel is the mean of its end points, rounded to nearest.
    customPaperFromControls(50, 50, &bg, &fg);
    CHECK(pack(bg) == 0xF4F0E5);   // (F1,F6) -> 244, (F4,EB) -> 240, (F6,D3) -> 229
}

TEST_CASE("paperColorsFor resolves built-in, legacy and custom papers")
{
    CHECK(pack(paperColorsFor("night", "").background) == 0x242726);
    CHECK(pack(paperColorsFor("sepia", "garbage").background) == 0xEFE4CD);
    CHECK(pack(paperColorsFor("unknown", "").background) == 0xEAE7DF);

    const PaperColors custom = paperColorsFor("custom", "bg=#F6EBD3;fg=#1C1C1C");
    CHECK(pack(custom.background) == 0xF6EBD3);
    CHECK(pack(custom.foreground) == 0x1C1C1C);
    CHECK(pack(custom.accent) == 0x1C1C1C);
    CHECK(isReadable(custom.background, custom.muted));

    // A missing, malformed or unreadable custom pair is Classic.
    CHECK(pack(paperColorsFor("custom", "").background) == 0xEAE7DF);
    CHECK(pack(paperColorsFor("custom", "bg=#F6EBD3").background) == 0xEAE7DF);
    CHECK(pack(paperColorsFor("custom", "bg=#FFFFFF;fg=#FEFEFE").background) == 0xEAE7DF);
}

TEST_CASE("control positions parse strictly and format canonically")
{
    int w = -1;
    int k = -1;
    CHECK(parseCustomControls("w=0;k=0", &w, &k));
    CHECK(w == 0);
    CHECK(k == 0);
    CHECK(parseCustomControls("w=100;k=37", &w, &k));
    CHECK(w == 100);
    CHECK(k == 37);

    const char *bad[] = {"", "w=50", "w=50;k=", "w=;k=5", "w=101;k=5", "w=5;k=101", "w=05;k=5",
                         "w=5;k=05", "w=1000;k=5", "w=5;k=1000", "w=-5;k=5", "w=5;k=5 ",
                         "W=5;k=5", "w=5;x=5", "w=5,k=5", "w=a;k=5", "w=5;k=5;"};
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CAPTURE(bad[i]);
        w = 7;
        k = 8;
        CHECK_FALSE(parseCustomControls(bad[i], &w, &k));
        CHECK(w == 7);   // outputs untouched on failure
        CHECK(k == 8);
    }

    CHECK(formatCustomControls(50, 5) == "w=50;k=5");
    CHECK(formatCustomControls(-3, 400) == "w=0;k=100");
    CHECK(parseCustomControls(formatCustomControls(12, 99), &w, &k));
    CHECK(w == 12);
    CHECK(k == 99);
}

TEST_CASE("stored positions are trusted only when they reproduce the stored pair")
{
    RenderColor bg;
    RenderColor fg;
    customPaperFromControls(30, 70, &bg, &fg);
    const std::string pair = formatCustom(bg, fg);

    int w = -1;
    int k = -1;
    CHECK(trustedCustomControls("w=30;k=70", pair, &w, &k));
    CHECK(w == 30);
    CHECK(k == 70);

    // Other positions, a pair from another formula, malformed texts and an empty key: unknown.
    w = -1;
    k = -1;
    CHECK_FALSE(trustedCustomControls("w=31;k=70", pair, &w, &k));
    CHECK_FALSE(trustedCustomControls("w=30;k=70", "bg=#FFFFFF;fg=#000000", &w, &k));
    CHECK_FALSE(trustedCustomControls("w=30;k=70", "garbage", &w, &k));
    CHECK_FALSE(trustedCustomControls("w=30", pair, &w, &k));
    CHECK_FALSE(trustedCustomControls("", pair, &w, &k));
    CHECK_FALSE(trustedCustomControls("", "", &w, &k));
    CHECK(w == -1);
    CHECK(k == -1);
}

TEST_CASE("positions whose ink was raised for contrast still reproduce their pair")
{
    // The raise is deterministic, so the same positions give the same pair on every load.
    RenderColor bg;
    RenderColor fg;
    int w = 100;
    int k = 0;
    const int used = customPaperFromControls(w, k, &bg, &fg);
    int tw = -1;
    int tk = -1;
    CHECK(trustedCustomControls(formatCustomControls(w, k), formatCustom(bg, fg), &tw, &tk));
    CHECK(tk == k);
    CHECK(used >= k);
    // The raised ink value is not the stored position: it reproduces the pair only when it equals
    // the pair of the stored position, which it does here because the raise gives the same colour.
    CHECK(trustedCustomControls(formatCustomControls(w, used), formatCustom(bg, fg), &tw, &tk));
}

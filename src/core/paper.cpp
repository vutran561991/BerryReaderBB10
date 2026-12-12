#include "paper.h"

#include <cmath>
#include <cstdio>

namespace berryreader {
namespace core {

namespace {

RenderColor rgb(unsigned long value)
{
    return RenderColor(static_cast<unsigned char>((value >> 16) & 0xFF),
                       static_cast<unsigned char>((value >> 8) & 0xFF),
                       static_cast<unsigned char>(value & 0xFF));
}

PaperColors palette(unsigned long bg, unsigned long fg, unsigned long muted, unsigned long accent,
                    unsigned long rule)
{
    PaperColors colors;
    colors.background = rgb(bg);
    colors.foreground = rgb(fg);
    colors.muted = rgb(muted);
    colors.accent = rgb(accent);
    colors.rule = rgb(rule);
    return colors;
}

/** Channel mix: (a * weightA + b * (100 - weightA)) / 100, rounded to nearest. */
unsigned char mixChannel(int a, int b, int weightA)
{
    return static_cast<unsigned char>((a * weightA + b * (100 - weightA) + 50) / 100);
}

RenderColor mix(const RenderColor &a, const RenderColor &b, int weightA)
{
    return RenderColor(mixChannel(a.red, b.red, weightA), mixChannel(a.green, b.green, weightA),
                       mixChannel(a.blue, b.blue, weightA));
}

/** Linear interpolation of a colour over 0..100. */
RenderColor lerp(unsigned long from, unsigned long to, int t)
{
    return mix(rgb(to), rgb(from), t);
}

/** Linear light of one sRGB channel (0..255) as in WCAG 2.x. */
double linear(unsigned char channel)
{
    const double c = channel / 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(const RenderColor &c)
{
    return 0.2126 * linear(c.red) + 0.7152 * linear(c.green) + 0.0722 * linear(c.blue);
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/** "#RRGGBB" at text[at ...]; false when it is not exactly that. */
bool parseHexColor(const std::string &text, std::size_t at, RenderColor *out)
{
    if (at + 7 > text.size() || text[at] != '#') {
        return false;
    }
    int v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = hexValue(text[at + 1 + static_cast<std::size_t>(i)]);
        if (v[i] < 0) {
            return false;
        }
    }
    *out = RenderColor(static_cast<unsigned char>(v[0] * 16 + v[1]),
                       static_cast<unsigned char>(v[2] * 16 + v[3]),
                       static_cast<unsigned char>(v[4] * 16 + v[5]));
    return true;
}

} // namespace

const char *paperIdName(PaperId id)
{
    switch (id) {
    case kPaperWarm: return "warm";
    case kPaperWhite: return "white";
    case kPaperNight: return "night";
    case kPaperCustom: return "custom";
    case kPaperClassic: break;
    }
    return "classic";
}

PaperId paperFromStored(const std::string &stored)
{
    if (stored == "warm" || stored == "sepia") return kPaperWarm;
    if (stored == "white" || stored == "light") return kPaperWhite;
    if (stored == "night" || stored == "dark") return kPaperNight;
    if (stored == "custom") return kPaperCustom;
    return kPaperClassic;
}

PaperColors paperColors(PaperId id)
{
    switch (id) {
    case kPaperWarm:
        return palette(0xEFE4CD, 0x352F26, 0x675D4D, 0x8A4B14, 0xD6C9AE);
    case kPaperWhite:
        return palette(0xFAFAFA, 0x202020, 0x5F5F5F, 0x0A6A9E, 0xD6D6D6);
    case kPaperNight:
        return palette(0x242726, 0xDAD9D1, 0xA3A39B, 0x6FB4E0, 0x454845);
    case kPaperCustom:
    case kPaperClassic:
        break;
    }
    return palette(0xEAE7DF, 0x292B29, 0x5E605C, 0x1F5F8B, 0xCFCBC0);
}

bool parseCustom(const std::string &text, RenderColor *background, RenderColor *foreground)
{
    // "bg=#RRGGBB;fg=#RRGGBB": 3 + 7 + 1 + 3 + 7 characters.
    if (text.size() != 21 || text.compare(0, 3, "bg=") != 0 || text[10] != ';'
        || text.compare(11, 3, "fg=") != 0) {
        return false;
    }
    RenderColor bg;
    RenderColor fg;
    if (!parseHexColor(text, 3, &bg) || !parseHexColor(text, 14, &fg)) {
        return false;
    }
    *background = bg;
    *foreground = fg;
    return true;
}

std::string formatCustom(const RenderColor &background, const RenderColor &foreground)
{
    char buffer[40];
    std::sprintf(buffer, "bg=#%02X%02X%02X;fg=#%02X%02X%02X", background.red, background.green,
                 background.blue, foreground.red, foreground.green, foreground.blue);
    return std::string(buffer);
}

PaperColors deriveCustom(const RenderColor &background, const RenderColor &foreground)
{
    PaperColors colors;
    colors.background = background;
    colors.foreground = foreground;
    colors.muted = mix(foreground, background, 72);
    if (!isReadable(background, colors.muted)) {
        colors.muted = foreground;
    }
    colors.accent = foreground;
    colors.rule = mix(foreground, background, 15);
    return colors;
}

int customPaperFromControls(int warmth, int ink, RenderColor *background, RenderColor *foreground)
{
    warmth = warmth < 0 ? 0 : (warmth > 100 ? 100 : warmth);
    ink = ink < 0 ? 0 : (ink > 100 ? 100 : ink);
    *background = lerp(0xF1F4F6, 0xF6EBD3, warmth);
    // ink 0 is the softest text (#4A4D4A), ink 100 the darkest (#1C1C1C).
    *foreground = lerp(0x4A4D4A, 0x1C1C1C, ink);
    while (ink < 100 && !isReadable(*background, *foreground)) {
        ++ink;
        *foreground = lerp(0x4A4D4A, 0x1C1C1C, ink);
    }
    return ink;
}

bool parseCustomControls(const std::string &text, int *warmth, int *ink)
{
    // "w=N;k=N" with N of 1..3 digits: the shortest form is 7 characters, the longest 11.
    if (text.size() < 7 || text.size() > 11 || text.compare(0, 2, "w=") != 0) {
        return false;
    }
    int values[2] = {0, 0};
    std::size_t at = 2;
    for (int part = 0; part < 2; ++part) {
        const std::size_t start = at;
        int value = 0;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9' && at - start < 3) {
            value = value * 10 + (text[at] - '0');
            ++at;
        }
        const std::size_t digits = at - start;
        if (digits == 0 || value > 100 || (digits > 1 && text[start] == '0')) {
            return false;
        }
        values[part] = value;
        if (part == 0) {
            if (text.compare(at, 3, ";k=") != 0) {
                return false;
            }
            at += 3;
        }
    }
    if (at != text.size()) {
        return false;
    }
    *warmth = values[0];
    *ink = values[1];
    return true;
}

std::string formatCustomControls(int warmth, int ink)
{
    warmth = warmth < 0 ? 0 : (warmth > 100 ? 100 : warmth);
    ink = ink < 0 ? 0 : (ink > 100 ? 100 : ink);
    char buffer[24];
    std::sprintf(buffer, "w=%d;k=%d", warmth, ink);
    return std::string(buffer);
}

bool trustedCustomControls(const std::string &controlsText, const std::string &pairText,
                           int *warmth, int *ink)
{
    int w = 0;
    int k = 0;
    RenderColor storedBg;
    RenderColor storedFg;
    if (!parseCustomControls(controlsText, &w, &k) || !parseCustom(pairText, &storedBg, &storedFg)) {
        return false;
    }
    RenderColor bg;
    RenderColor fg;
    customPaperFromControls(w, k, &bg, &fg);
    if (bg.red != storedBg.red || bg.green != storedBg.green || bg.blue != storedBg.blue ||
        fg.red != storedFg.red || fg.green != storedFg.green || fg.blue != storedFg.blue) {
        return false;
    }
    *warmth = w;
    *ink = k;
    return true;
}

PaperColors paperColorsFor(const std::string &storedPaper, const std::string &customText)
{
    const PaperId id = paperFromStored(storedPaper);
    if (id == kPaperCustom) {
        RenderColor bg;
        RenderColor fg;
        if (parseCustom(customText, &bg, &fg) && isReadable(bg, fg)) {
            return deriveCustom(bg, fg);
        }
        return paperColors(kPaperClassic);
    }
    return paperColors(id);
}

double contrastRatio(const RenderColor &a, const RenderColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    const double lighter = la > lb ? la : lb;
    const double darker = la > lb ? lb : la;
    return (lighter + 0.05) / (darker + 0.05);
}

bool isReadable(const RenderColor &background, const RenderColor &foreground)
{
    return contrastRatio(background, foreground) >= kMinReadableContrast;
}

} // namespace core
} // namespace berryreader

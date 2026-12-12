#include "readercommand.h"

#include <cstdio>
#include <cstdlib>

#include "paper.h"

namespace berryreader {
namespace core {

ReaderStyle::ReaderStyle()
    : fontSize(20), paper("classic"), lineHeightPct(155), marginPx(20), align("book"),
      paragraphSpacing("normal"), firstLineIndent("book"), paged(false)
{
}

namespace {

int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/** Decimal text of a clamped style value (all of them are small and not negative). */
std::string num(int value)
{
    char buffer[16];
    std::sprintf(buffer, "%d", value);
    return std::string(buffer);
}

/** A whole decimal number of at most 4 digits, or `fallback`. */
int parseSmallNumber(const std::string &text, int fallback)
{
    if (text.empty() || text.size() > 4) {
        return fallback;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return fallback;
        }
    }
    return std::atoi(text.c_str());
}

} // namespace

ReaderStyle clampReaderStyle(const ReaderStyle &style)
{
    ReaderStyle s = style;
    s.fontSize = clampInt(s.fontSize, kReaderMinFont, kReaderMaxFont);
    s.lineHeightPct = clampInt(s.lineHeightPct, 100, 250);
    s.marginPx = clampInt(s.marginPx, 0, 80);
    // A custom pair is kept only in its canonical form and only when the text is readable on it.
    RenderColor bg;
    RenderColor fg;
    if (parseCustom(s.paperCustom, &bg, &fg) && isReadable(bg, fg)) {
        s.paperCustom = formatCustom(bg, fg);
    } else {
        s.paperCustom.clear();
    }
    s.paper = paperIdName(paperFromStored(s.paper));
    if (s.paper == "custom" && s.paperCustom.empty()) {
        s.paper = "classic";
    }
    if (s.align != "book" && s.align != "left" && s.align != "justify") {
        s.align = "book";
    }
    if (s.paragraphSpacing != "compact" && s.paragraphSpacing != "normal" &&
        s.paragraphSpacing != "open") {
        s.paragraphSpacing = "normal";
    }
    if (s.firstLineIndent != "book" && s.firstLineIndent != "none" && s.firstLineIndent != "1em" &&
        s.firstLineIndent != "1.5em") {
        s.firstLineIndent = "book";
    }
    return s;
}

std::string fnv1a64Hex(const std::string &text)
{
    // 64-bit FNV-1a, computed in two 32-bit halves: C++03 has no portable 64-bit integer type.
    unsigned long hi = 0xcbf29ce4UL;
    unsigned long lo = 0x84222325UL;
    for (std::size_t i = 0; i < text.size(); ++i) {
        lo ^= static_cast<unsigned char>(text[i]);
        // (hi:lo) * 0x00000100000001B3 modulo 2^64: lo * 0x1B3 is split into 16-bit halves
        // so no product exceeds 32 bits; lo * 2^40 adds (lo << 8) to the high word.
        const unsigned long loLo = (lo & 0xFFFFUL) * 0x1B3UL;
        const unsigned long loHi = ((lo >> 16) & 0xFFFFUL) * 0x1B3UL;
        const unsigned long newLo = (loLo + ((loHi & 0xFFFFUL) << 16)) & 0xFFFFFFFFUL;
        const unsigned long carry = (loHi + (loLo >> 16)) >> 16;
        hi = (hi * 0x1B3UL + (lo << 8) + carry) & 0xFFFFFFFFUL;
        lo = newLo;
    }
    static const char hex[] = "0123456789abcdef";
    std::string out;
    for (int shift = 28; shift >= 0; shift -= 4) {
        out += hex[(hi >> shift) & 15];
    }
    for (int shift = 28; shift >= 0; shift -= 4) {
        out += hex[(lo >> shift) & 15];
    }
    return out;
}

std::string fontConfigKey(const std::string &fontId, const ReaderStyle &raw)
{
    const ReaderStyle s = clampReaderStyle(raw);
    return "fk2-" + fnv1a64Hex("v2|" + fontId + "|" + num(s.fontSize) + "|" +
                               num(s.lineHeightPct) + "|" + num(s.marginPx) + "|" + s.align + "|" +
                               s.paragraphSpacing + "|" + s.firstLineIndent);
}

ReaderStyle readerStyleFromText(const std::string &fontSize, const std::string &lineHeightPct,
                                const std::string &marginPx, const std::string &align,
                                const std::string &paper, const std::string &paragraphSpacing,
                                const std::string &firstLineIndent, const std::string &paperCustom)
{
    ReaderStyle style;
    style.fontSize = parseSmallNumber(fontSize, style.fontSize);
    style.lineHeightPct = parseSmallNumber(lineHeightPct, style.lineHeightPct);
    style.marginPx = parseSmallNumber(marginPx, style.marginPx);
    if (!align.empty()) {
        style.align = align;
    }
    if (!paper.empty()) {
        style.paper = paper;  // a legacy theme id is mapped by clampReaderStyle
    }
    if (!paragraphSpacing.empty()) {
        style.paragraphSpacing = paragraphSpacing;
    }
    if (!firstLineIndent.empty()) {
        style.firstLineIndent = firstLineIndent;
    }
    style.paperCustom = paperCustom;
    return clampReaderStyle(style);
}

} // namespace core
} // namespace berryreader

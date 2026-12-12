#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

bool isContinuation(unsigned char b)
{
    return (b & 0xC0) == 0x80;
}

} // namespace

RenderColor RenderColor::premultiplied() const
{
    const unsigned int a = alpha;
    return RenderColor(static_cast<unsigned char>((red * a + 127) / 255),
                       static_cast<unsigned char>((green * a + 127) / 255),
                       static_cast<unsigned char>((blue * a + 127) / 255), alpha);
}

bool RenderColor::operator==(const RenderColor &other) const
{
    return red == other.red && green == other.green && blue == other.blue && alpha == other.alpha;
}

long ShapedRun::totalAdvance() const
{
    long sum = 0;
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        sum += glyphs[i].xAdvance;
    }
    return sum;
}

bool ShapedRun::hasMissingGlyph() const
{
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        if (glyphs[i].glyphId == 0) {
            return true;
        }
    }
    return false;
}

bool GlyphKey::operator<(const GlyphKey &other) const
{
    if (fontIndex != other.fontIndex) {
        return fontIndex < other.fontIndex;
    }
    if (pixelSize != other.pixelSize) {
        return pixelSize < other.pixelSize;
    }
    return glyphId < other.glyphId;
}

bool GlyphKey::operator==(const GlyphKey &other) const
{
    return fontIndex == other.fontIndex && glyphId == other.glyphId && pixelSize == other.pixelSize;
}

bool decodeUtf8(const std::string &text, std::size_t *pos, unsigned long *codepoint)
{
    if (*pos >= text.size()) {
        return false;
    }
    const unsigned char lead = static_cast<unsigned char>(text[*pos]);
    std::size_t length = 0;
    unsigned long value = 0;
    unsigned long minimum = 0;
    if (lead < 0x80) {
        *codepoint = lead;
        ++*pos;
        return true;
    } else if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2; value = lead & 0x1F; minimum = 0x80;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3; value = lead & 0x0F; minimum = 0x800;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4; value = lead & 0x07; minimum = 0x10000;
    }
    bool valid = length != 0 && *pos + length <= text.size();
    for (std::size_t i = 1; valid && i < length; ++i) {
        const unsigned char b = static_cast<unsigned char>(text[*pos + i]);
        valid = isContinuation(b);
        value = (value << 6) | (b & 0x3F);
    }
    // Overlong forms, UTF-16 surrogates and values past U+10FFFF are not text.
    if (valid && (value < minimum || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))) {
        valid = false;
    }
    if (!valid) {
        *codepoint = kReplacementCharacter;
        ++*pos;
        return true;
    }
    *codepoint = value;
    *pos += length;
    return true;
}

void appendUtf8(std::string *out, unsigned long cp)
{
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        cp = kReplacementCharacter;
    }
    if (cp < 0x80) {
        out->push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::size_t codepointCount(const std::string &text)
{
    std::size_t pos = 0;
    std::size_t count = 0;
    unsigned long cp = 0;
    while (decodeUtf8(text, &pos, &cp)) {
        ++count;
    }
    return count;
}

std::size_t byteOffsetForCodepoint(const std::string &text, std::size_t index)
{
    std::size_t pos = 0;
    unsigned long cp = 0;
    for (std::size_t i = 0; i < index && decodeUtf8(text, &pos, &cp); ++i) {
    }
    return pos;
}

std::size_t codepointIndexForByte(const std::string &text, std::size_t byteOffset)
{
    std::size_t pos = 0;
    std::size_t count = 0;
    unsigned long cp = 0;
    while (pos < byteOffset && decodeUtf8(text, &pos, &cp)) {
        ++count;
    }
    return count;
}

void utf8ToUtf16(const std::string &text, std::vector<unsigned short> *units,
                 std::vector<std::size_t> *unitToByte)
{
    units->clear();
    if (unitToByte) {
        unitToByte->clear();
    }
    std::size_t pos = 0;
    unsigned long cp = 0;
    std::size_t start = 0;
    while (decodeUtf8(text, &pos, &cp)) {
        if (cp >= 0x10000) {
            const unsigned long v = cp - 0x10000;
            units->push_back(static_cast<unsigned short>(0xD800 + (v >> 10)));
            units->push_back(static_cast<unsigned short>(0xDC00 + (v & 0x3FF)));
            if (unitToByte) {
                unitToByte->push_back(start);
                unitToByte->push_back(start);
            }
        } else {
            units->push_back(static_cast<unsigned short>(cp));
            if (unitToByte) {
                unitToByte->push_back(start);
            }
        }
        start = pos;
    }
    if (unitToByte) {
        unitToByte->push_back(text.size());
    }
}

} // namespace core
} // namespace berryreader

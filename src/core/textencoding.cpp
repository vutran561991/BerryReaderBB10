#include "textencoding.h"

namespace berryreader {
namespace core {

namespace {

/** Windows-1252, bytes 0x80..0x9F; 0 marks a byte with no character. */
const unsigned short kCp1252High[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
};

/** Windows-1258, bytes 0x80..0x9F. */
const unsigned short kCp1258High[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0, 0x2039, 0x0152, 0, 0, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0, 0x203A, 0x0153, 0, 0, 0x0178
};

/**
 * The character of one byte in a single-byte encoding, or 0 for a byte that has none.
 * Bytes 0x00..0x7F are ASCII; 0xA0..0xFF are Latin-1 except the Vietnamese letters and the
 * combining tone marks that Windows-1258 puts in the slots of a few Latin-1 letters.
 */
unsigned long singleByteCharacter(TextEncoding encoding, unsigned char byte)
{
    if (byte < 0x80) {
        return byte;
    }
    if (byte < 0xA0) {
        return encoding == kEncodingWindows1258 ? kCp1258High[byte - 0x80] : kCp1252High[byte - 0x80];
    }
    if (encoding == kEncodingWindows1258) {
        switch (byte) {
        case 0xC3: return 0x0102;  // A with breve
        case 0xCC: return 0x0300;  // combining grave
        case 0xD0: return 0x0110;  // D with stroke
        case 0xD2: return 0x0309;  // combining hook above
        case 0xD5: return 0x01A0;  // O with horn
        case 0xDD: return 0x01AF;  // U with horn
        case 0xDE: return 0x0303;  // combining tilde
        case 0xE3: return 0x0103;  // a with breve
        case 0xEC: return 0x0301;  // combining acute
        case 0xF0: return 0x0111;  // d with stroke
        case 0xF2: return 0x0323;  // combining dot below
        case 0xF5: return 0x01A1;  // o with horn
        case 0xFD: return 0x01B0;  // u with horn
        case 0xFE: return 0x20AB;  // dong sign
        default: break;
        }
    }
    return byte;
}

/** Appends one code point as UTF-8 (the caller guarantees a scalar value). */
void appendUtf8(unsigned long cp, std::string *out)
{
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

bool equalsIgnoreCase(const std::string &a, const char *b)
{
    std::size_t i = 0;
    for (; i < a.size() && b[i] != '\0'; ++i) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != b[i]) {
            return false;
        }
    }
    return i == a.size() && b[i] == '\0';
}

} // namespace

const char *textEncodingName(TextEncoding encoding)
{
    switch (encoding) {
    case kEncodingUtf8: return "utf-8";
    case kEncodingUtf16Le: return "utf-16le";
    case kEncodingUtf16Be: return "utf-16be";
    case kEncodingWindows1252: return "windows-1252";
    case kEncodingWindows1258: return "windows-1258";
    }
    return "unknown";
}

bool textEncodingFromName(const std::string &name, TextEncoding *encoding)
{
    static const TextEncoding all[] = { kEncodingUtf8, kEncodingUtf16Le, kEncodingUtf16Be,
                                        kEncodingWindows1252, kEncodingWindows1258 };
    for (std::size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        if (equalsIgnoreCase(name, textEncodingName(all[i]))) {
            *encoding = all[i];
            return true;
        }
    }
    return false;
}

bool isSingleByteEncoding(TextEncoding encoding)
{
    return encoding == kEncodingWindows1252 || encoding == kEncodingWindows1258;
}

TextDecoder::TextDecoder(TextEncoding encoding)
    : m_encoding(encoding)
    , m_replacements(0)
    , m_atStart(true)
    , m_need(0)
    , m_cp(0)
    , m_min(0)
    , m_haveByte(false)
    , m_firstByte(0)
    , m_high(0)
{
}

std::size_t TextDecoder::replacements() const
{
    return m_replacements;
}

void TextDecoder::put(unsigned long codePoint, std::string *out)
{
    if (m_atStart) {
        m_atStart = false;
        if (codePoint == 0xFEFF) {
            return;  // byte order mark
        }
    }
    appendUtf8(codePoint, out);
}

void TextDecoder::replace(std::string *out)
{
    ++m_replacements;
    put(0xFFFD, out);
}

void TextDecoder::add(const char *data, std::size_t size, std::string *out)
{
    for (std::size_t i = 0; i < size; ++i) {
        const unsigned char byte = static_cast<unsigned char>(data[i]);
        switch (m_encoding) {
        case kEncodingUtf8:
            byteUtf8(byte, out);
            break;
        case kEncodingUtf16Le:
        case kEncodingUtf16Be:
            byteUtf16(byte, out);
            break;
        case kEncodingWindows1252:
        case kEncodingWindows1258: {
            const unsigned long cp = singleByteCharacter(m_encoding, byte);
            if (cp == 0 && byte != 0) {
                replace(out);
            } else {
                put(cp, out);
            }
            break;
        }
        }
    }
}

void TextDecoder::finish(std::string *out)
{
    if (m_need > 0) {
        m_need = 0;
        replace(out);
    }
    if (m_haveByte) {
        m_haveByte = false;
        replace(out);
    }
    if (m_high != 0) {
        m_high = 0;
        replace(out);
    }
}

void TextDecoder::byteUtf8(unsigned char byte, std::string *out)
{
    if (m_need > 0) {
        if ((byte & 0xC0) == 0x80) {
            m_cp = (m_cp << 6) | (byte & 0x3F);
            if (--m_need == 0) {
                const bool scalar = m_cp >= m_min && m_cp <= 0x10FFFF &&
                                    !(m_cp >= 0xD800 && m_cp <= 0xDFFF);
                if (scalar) {
                    put(m_cp, out);
                } else {
                    replace(out);  // overlong form, surrogate or beyond U+10FFFF
                }
            }
            return;
        }
        // The sequence ended early: one replacement, then this byte starts a new character.
        m_need = 0;
        replace(out);
    }
    if (byte < 0x80) {
        put(byte, out);
    } else if (byte >= 0xC2 && byte <= 0xDF) {
        m_need = 1;
        m_cp = byte & 0x1F;
        m_min = 0x80;
    } else if (byte >= 0xE0 && byte <= 0xEF) {
        m_need = 2;
        m_cp = byte & 0x0F;
        m_min = 0x800;
    } else if (byte >= 0xF0 && byte <= 0xF4) {
        m_need = 3;
        m_cp = byte & 0x07;
        m_min = 0x10000;
    } else {
        replace(out);  // a stray continuation byte, 0xC0, 0xC1 or 0xF5..0xFF
    }
}

void TextDecoder::byteUtf16(unsigned char byte, std::string *out)
{
    if (!m_haveByte) {
        m_firstByte = byte;
        m_haveByte = true;
        return;
    }
    m_haveByte = false;
    const unsigned long unit = m_encoding == kEncodingUtf16Le
        ? (static_cast<unsigned long>(byte) << 8) | m_firstByte
        : (static_cast<unsigned long>(m_firstByte) << 8) | byte;
    unitUtf16(unit, out);
}

void TextDecoder::unitUtf16(unsigned long unit, std::string *out)
{
    if (m_high != 0) {
        const unsigned long high = m_high;
        m_high = 0;
        if (unit >= 0xDC00 && unit <= 0xDFFF) {
            put(0x10000 + ((high - 0xD800) << 10) + (unit - 0xDC00), out);
            return;
        }
        replace(out);  // the high surrogate had no partner; this unit is read again below
    }
    if (unit >= 0xD800 && unit <= 0xDBFF) {
        m_high = unit;
    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
        replace(out);
    } else {
        put(unit, out);
    }
}

EncodingDetector::EncodingDetector(TextEncoding fallback)
    : m_fallback(isSingleByteEncoding(fallback) ? fallback : kDefaultFallbackEncoding)
    , m_headSize(0)
    , m_decided(false)
    , m_check(kEncodingUtf8)
    , m_validating(false)
    , m_sawNul(false)
{
    m_head[0] = m_head[1] = m_head[2] = m_head[3] = 0;
}

void EncodingDetector::add(const char *data, std::size_t size)
{
    std::size_t i = 0;
    while (!m_decided && i < size) {
        m_head[m_headSize++] = static_cast<unsigned char>(data[i++]);
        if (m_headSize == 4) {
            decide();
        }
    }
    if (m_decided && i < size) {
        scan(data + i, size - i);
    }
}

void EncodingDetector::decide()
{
    m_decided = true;
    m_validating = true;
    std::size_t skip = 0;
    const unsigned char *h = m_head;
    if (m_headSize == 4 && ((h[0] == 0xFF && h[1] == 0xFE && h[2] == 0 && h[3] == 0) ||
                            (h[0] == 0 && h[1] == 0 && h[2] == 0xFE && h[3] == 0xFF))) {
        m_result.verdict = kVerdictUnsupported;  // UTF-32
        m_validating = false;
        return;
    }
    if (m_headSize >= 3 && h[0] == 0xEF && h[1] == 0xBB && h[2] == 0xBF) {
        m_result.fromBom = true;
        skip = 3;
    } else if (m_headSize >= 2 && h[0] == 0xFF && h[1] == 0xFE) {
        m_result.encoding = kEncodingUtf16Le;
        m_result.fromBom = true;
        m_validating = false;
    } else if (m_headSize >= 2 && h[0] == 0xFE && h[1] == 0xFF) {
        m_result.encoding = kEncodingUtf16Be;
        m_result.fromBom = true;
        m_validating = false;
    }
    scan(reinterpret_cast<const char *>(h) + skip, m_headSize - skip);
}

void EncodingDetector::scan(const char *data, std::size_t size)
{
    if (!m_validating) {
        return;
    }
    for (std::size_t i = 0; i < size; ++i) {
        if (data[i] == '\0') {
            m_sawNul = true;
        }
    }
    m_scratch.clear();  // the converted text is not needed, only the count of invalid bytes
    m_check.add(data, size, &m_scratch);
}

EncodingDetection EncodingDetector::finish()
{
    if (!m_decided && m_headSize > 0) {
        decide();
    }
    if (m_validating) {
        m_scratch.clear();
        m_check.finish(&m_scratch);
        if (m_sawNul) {
            m_result.verdict = kVerdictBinary;
        } else if (!m_result.fromBom && m_check.replacements() > 0) {
            m_result.encoding = m_fallback;
        }
    }
    return m_result;
}

} // namespace core
} // namespace berryreader

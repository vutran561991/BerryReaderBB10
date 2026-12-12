#ifndef BERRYREADER_CORE_LAYOUTCODECINTERNAL_H
#define BERRYREADER_CORE_LAYOUTCODECINTERNAL_H

// Internal to layoutcodec.cpp and layoutdecode.cpp; not a public API.
// Platform-independent core: standard C++03 only.

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {
namespace layoutcodec_internal {

const char kMagic[4] = {'B', 'L', 'C', '1'};

// Decoded-element caps. They bound the memory a (possibly corrupt) file can make the decoder
// allocate; a real three-chunk window is far below them. encodeLayoutWindow() refuses a window
// over the same caps, so everything that is written can be read back.
const std::size_t kMaxLines = 100000;
const std::size_t kMaxRuns = 100000;
const std::size_t kMaxGlyphs = 400000;
const std::size_t kMaxKeyStringBytes = 96;

// Smallest encoded size of one element: a count must fit in the bytes that remain.
const std::size_t kMinBlockBytes = 10;
const std::size_t kMinLineBytes = 14;
const std::size_t kMinRunBytes = 6;
const std::size_t kMinGlyphBytes = 6;

inline bool isNameChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '-' || c == '_';
}

inline bool isNamePart(const std::string &text)
{
    if (text.empty() || text.size() > kMaxKeyStringBytes) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!isNameChar(text[i])) {
            return false;
        }
    }
    return true;
}

/** Bounds-checked reader over the payload; every failure sticks (`ok()` stays false). */
class ByteReader
{
public:
    ByteReader(const unsigned char *data, std::size_t size) : m_data(data), m_size(size), m_pos(0), m_ok(true) {}

    bool ok() const { return m_ok; }
    std::size_t remaining() const { return m_size - m_pos; }

    unsigned long long var()
    {
        unsigned long long value = 0;
        for (int shift = 0; shift < 70; shift += 7) {
            if (m_pos >= m_size) {
                return fail();
            }
            const unsigned char byte = m_data[m_pos++];
            if (shift == 63 && byte > 1) {
                return fail();
            }
            value |= static_cast<unsigned long long>(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) {
                return value;
            }
        }
        return fail();
    }

    long long sgn()
    {
        const unsigned long long u = var();
        return static_cast<long long>(u >> 1) ^ -static_cast<long long>(u & 1ULL);
    }

    /** A varint that must fit an unsigned long (32 bits on the device). */
    unsigned long ulong()
    {
        const unsigned long long v = var();
        if (v > 0xFFFFFFFFULL) {
            fail();
            return 0;
        }
        return static_cast<unsigned long>(v);
    }

    /** A signed varint that must fit an int. */
    int sint()
    {
        const long long v = sgn();
        if (v < -2147483648LL || v > 2147483647LL) {
            fail();
            return 0;
        }
        return static_cast<int>(v);
    }

    std::string str()
    {
        const unsigned long long len = var();
        if (!m_ok || len > kMaxKeyStringBytes || len > remaining()) {
            fail();
            return std::string();
        }
        const std::string text(reinterpret_cast<const char *>(m_data + m_pos),
                               static_cast<std::size_t>(len));
        m_pos += static_cast<std::size_t>(len);
        return text;
    }

    /** Reads a count and checks that `count` elements of at least `minBytes` can still follow. */
    std::size_t count(std::size_t minBytes, std::size_t cap)
    {
        const unsigned long long n = var();
        if (!m_ok || n > cap || n * minBytes > remaining()) {
            fail();
            return 0;
        }
        return static_cast<std::size_t>(n);
    }

    unsigned char byte()
    {
        if (m_pos >= m_size) {
            fail();
            return 0;
        }
        return m_data[m_pos++];
    }

private:
    unsigned long long fail()
    {
        m_ok = false;
        return 0;
    }

    const unsigned char *m_data;
    std::size_t m_size;
    std::size_t m_pos;
    bool m_ok;
};

} // namespace layoutcodec_internal
} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_FONTBYTES_H
#define BERRYREADER_CORE_FONTBYTES_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Internal to the font file check (fontfile.cpp, fontcmap.cpp): big-endian reads and the
// overflow-safe bounds test of sfnt data.

#include <cstddef>

namespace berryreader {
namespace core {
namespace fontbytes {

/** Big-endian 16-bit value at `p` (the caller checked the bounds). */
inline unsigned read16(const unsigned char *p)
{
    return (static_cast<unsigned>(p[0]) << 8) | p[1];
}

/** Big-endian 32-bit value at `p` (the caller checked the bounds). */
inline unsigned long read32(const unsigned char *p)
{
    return (static_cast<unsigned long>(p[0]) << 24) | (static_cast<unsigned long>(p[1]) << 16) |
           (static_cast<unsigned long>(p[2]) << 8) | p[3];
}

/** Whether `length` bytes at `offset` fit in a buffer of `size` bytes (no overflow). */
inline bool fits(std::size_t offset, std::size_t length, std::size_t size)
{
    return offset <= size && length <= size - offset;
}

} // namespace fontbytes
} // namespace core
} // namespace berryreader

#endif

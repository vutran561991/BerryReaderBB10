#ifndef BERRYREADER_CORE_BYTESIZE_H
#define BERRYREADER_CORE_BYTESIZE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// A byte count split into the parts of a short size text ("240 KB", "1.8 MB"), so the library
// (Book details) and the Storage page show sizes the same way. The platform turns the parts into
// translated text; no floating point is used.

namespace berryreader {
namespace core {

/** The unit of a ByteSizeParts. Binary units (1 KB = 1024 bytes), as file managers show them. */
enum ByteUnit {
    kByteUnitB,
    kByteUnitKB,
    kByteUnitMB,
    kByteUnitGB
};

/** A size as "whole[.tenths] unit". `tenths` (0..9) is only used for MB and GB. */
struct ByteSizeParts {
    ByteSizeParts() : unit(kByteUnitB), whole(0), tenths(0) {}
    ByteUnit unit;
    unsigned long long whole;
    unsigned int tenths;
};

/**
 * Splits `bytes` into the parts of a short size text, rounded to the nearest value shown:
 * below 1 KB in bytes; below 1 MB in whole KB; below 1 GB in MB with one decimal; above in GB with
 * one decimal. A value that rounds up to the next unit (1,048,575 bytes) moves to that unit.
 */
ByteSizeParts byteSizeParts(unsigned long long bytes);

} // namespace core
} // namespace berryreader

#endif

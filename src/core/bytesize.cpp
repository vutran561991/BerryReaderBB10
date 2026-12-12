#include "bytesize.h"

namespace berryreader {
namespace core {

namespace {

typedef unsigned long long U64;

const U64 kKb = 1024ULL;
const U64 kMb = 1024ULL * 1024ULL;
const U64 kGb = 1024ULL * 1024ULL * 1024ULL;

/** `bytes` in units of `unitBytes` with one decimal, rounded to nearest: whole part and tenth. */
ByteSizeParts withTenths(U64 bytes, U64 unitBytes, ByteUnit unit)
{
    // Whole units and the remainder are split first, so nothing overflows for any 64-bit size.
    U64 whole = bytes / unitBytes;
    const U64 rest = bytes % unitBytes;
    U64 tenth = (rest * 10ULL + unitBytes / 2ULL) / unitBytes;   // rest < 2^40: no overflow
    if (tenth >= 10ULL) {
        ++whole;
        tenth = 0;
    }
    ByteSizeParts parts;
    parts.unit = unit;
    parts.whole = whole;
    parts.tenths = static_cast<unsigned int>(tenth);
    return parts;
}

} // namespace

ByteSizeParts byteSizeParts(unsigned long long bytes)
{
    ByteSizeParts parts;
    if (bytes < kKb) {
        parts.unit = kByteUnitB;
        parts.whole = bytes;
        return parts;
    }
    if (bytes < kMb) {
        const U64 kb = (bytes + kKb / 2ULL) / kKb;
        if (kb < kKb) {
            parts.unit = kByteUnitKB;
            parts.whole = kb;
            return parts;
        }
        // Sizes that round to 1024 KB are 1.0 MB.
        parts.unit = kByteUnitMB;
        parts.whole = 1;
        return parts;
    }
    if (bytes < kGb) {
        const ByteSizeParts mb = withTenths(bytes, kMb, kByteUnitMB);
        if (mb.whole < 1024ULL) {
            return mb;
        }
        parts.unit = kByteUnitGB;
        parts.whole = 1;
        return parts;
    }
    return withTenths(bytes, kGb, kByteUnitGB);
}

} // namespace core
} // namespace berryreader

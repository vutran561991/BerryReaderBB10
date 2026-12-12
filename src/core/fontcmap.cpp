#include "fontcmap.h"

#include "fontbytes.h"

namespace berryreader {
namespace core {

namespace {

using fontbytes::fits;
using fontbytes::read16;
using fontbytes::read32;

const unsigned kMaxCmapEncodings = 64;
/** Groups per format 12 subtable; bounds the lookup time of a hostile file. */
const unsigned long kMaxCmapGroups = 65536;

/**
 * Glyph of `c` in a format 4 subtable at `sub` (bounds already checked), 0 for none. Every
 * segment visited adds one to `steps`; the search stops once it passes kMaxCmapLookupSteps.
 */
unsigned glyphFormat4(const unsigned char *sub, std::size_t subSize, unsigned long c,
                      unsigned long *steps)
{
    if (c > 0xFFFF) {
        return 0;
    }
    const unsigned segX2 = read16(sub + 6);
    const unsigned segCount = segX2 / 2;
    const std::size_t endPos = 14;
    const std::size_t startPos = endPos + segX2 + 2;
    const std::size_t deltaPos = startPos + segX2;
    const std::size_t rangePos = deltaPos + segX2;
    for (unsigned s = 0; s < segCount; ++s) {
        if (++*steps > kMaxCmapLookupSteps) {
            return 0;
        }
        const unsigned end = read16(sub + endPos + 2 * s);
        if (end < c) {
            continue;
        }
        const unsigned start = read16(sub + startPos + 2 * s);
        if (start > c) {
            return 0;
        }
        const unsigned delta = read16(sub + deltaPos + 2 * s);
        const unsigned rangeOffset = read16(sub + rangePos + 2 * s);
        if (rangeOffset == 0) {
            return static_cast<unsigned>((c + delta) & 0xFFFF);
        }
        // idRangeOffset is relative to its own position in the subtable.
        const std::size_t at = rangePos + 2 * s + rangeOffset + 2 * (c - start);
        if (!fits(at, 2, subSize)) {
            return 0;
        }
        const unsigned glyph = read16(sub + at);
        return glyph == 0 ? 0 : static_cast<unsigned>((glyph + delta) & 0xFFFF);
    }
    return 0;
}

/**
 * Glyph of `c` in a format 12 subtable at `sub` (bounds already checked), 0 for none. Groups
 * are sorted by their first code point (OpenType spec), so the search stops at the first group
 * past `c`; an unsorted hostile table only gets a wrong coverage answer, and `steps` (one per
 * group visited, capped at kMaxCmapLookupSteps) bounds its time.
 */
unsigned long glyphFormat12(const unsigned char *sub, unsigned long groups, unsigned long c,
                            unsigned long *steps)
{
    for (unsigned long g = 0; g < groups; ++g) {
        if (++*steps > kMaxCmapLookupSteps) {
            return 0;
        }
        const unsigned char *group = sub + 16 + 12 * g;
        const unsigned long first = read32(group);
        if (first > c) {
            return 0;
        }
        const unsigned long last = read32(group + 4);
        if (c <= last) {
            return read32(group + 8) + (c - first);
        }
    }
    return 0;
}

/** A Unicode cmap subtable that passed its bounds checks. */
struct Subtable {
    const unsigned char *data;
    std::size_t size;
    unsigned format;
    unsigned long groups;
};

/** Checks one subtable; false when it is not a usable, intact format 4 or 12 subtable. */
bool readSubtable(const unsigned char *cmap, std::size_t cmapSize, std::size_t offset,
                  Subtable *out)
{
    if (!fits(offset, 4, cmapSize)) {
        return false;
    }
    const unsigned char *sub = cmap + offset;
    const unsigned format = read16(sub);
    if (format == 4) {
        if (!fits(offset, 14, cmapSize)) {
            return false;
        }
        const std::size_t length = read16(sub + 2);
        const unsigned segX2 = read16(sub + 6);
        const std::size_t needed = 16 + 4 * static_cast<std::size_t>(segX2);
        const std::size_t available = cmapSize - offset;
        if (segX2 == 0 || segX2 % 2 != 0 || needed > available) {
            return false;
        }
        out->data = sub;
        // The 16-bit length field wraps in some large real fonts: then the rest of the cmap
        // table is the limit. Every read is still checked against out->size.
        out->size = length >= needed && length <= available ? length : available;
        out->format = 4;
        out->groups = 0;
        return true;
    }
    if (format == 12) {
        if (!fits(offset, 16, cmapSize)) {
            return false;
        }
        const unsigned long length = read32(sub + 4);
        const unsigned long groups = read32(sub + 12);
        // Bound the group count by the bytes that are really there before multiplying.
        if (groups > kMaxCmapGroups || groups > (cmapSize - offset - 16) / 12 ||
            length < 16 + 12 * groups ||
            !fits(offset, length, cmapSize)) {
            return false;
        }
        out->data = sub;
        out->size = length;
        out->format = 12;
        out->groups = groups;
        return true;
    }
    return false;
}

bool hasGlyph(const Subtable *subs, unsigned count, unsigned long c, unsigned long *steps)
{
    for (unsigned i = 0; i < count; ++i) {
        const unsigned long glyph = subs[i].format == 4
            ? glyphFormat4(subs[i].data, subs[i].size, c, steps)
            : glyphFormat12(subs[i].data, subs[i].groups, c, steps);
        if (glyph != 0) {
            return true;
        }
    }
    return false;
}

} // namespace

FontFileError measureFontCmap(const unsigned char *cmap, std::size_t size, std::size_t *missing)
{
    if (size < 4) {
        return kFontBadCmap;
    }
    const unsigned encodings = read16(cmap + 2);
    if (encodings == 0 || !fits(4, 8 * static_cast<std::size_t>(encodings), size)) {
        return kFontBadCmap;
    }
    Subtable subs[kMaxCmapEncodings];
    unsigned used = 0;
    for (unsigned i = 0; i < encodings && i < kMaxCmapEncodings; ++i) {
        const unsigned char *record = cmap + 4 + 8 * i;
        const unsigned platform = read16(record);
        const unsigned encoding = read16(record + 2);
        // Unicode platform (0), or Windows (3) with BMP (1) or full Unicode (10).
        const bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        if (!unicode || !readSubtable(cmap, size, read32(record + 4), &subs[used])) {
            continue;
        }
        // Several records may point at one subtable (64 records at one 65,536-group table
        // would otherwise cost 64 full scans per code point): each subtable is read once.
        bool seen = false;
        for (unsigned k = 0; k < used && !seen; ++k) {
            seen = subs[k].data == subs[used].data;
        }
        if (!seen) {
            ++used;
        }
    }
    if (used == 0) {
        return kFontBadCmap;
    }
    std::size_t count = 0;
    unsigned long steps = 0;
    for (std::size_t i = 0; i < vietnameseCodePointCount(); ++i) {
        if (!hasGlyph(subs, used, vietnameseCodePointAt(i), &steps)) {
            ++count;
        }
        if (steps > kMaxCmapLookupSteps) {
            return kFontBadCmap;
        }
    }
    *missing = count;
    return kFontOk;
}

} // namespace core
} // namespace berryreader

#ifndef BERRYREADER_CORE_FONTCMAP_H
#define BERRYREADER_CORE_FONTCMAP_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>

#include "fontfile.h"

namespace berryreader {
namespace core {

/**
 * The 'cmap' part of checkFontFile (split from fontfile.cpp): reads the Unicode
 * subtables (platform 0, or Windows with BMP or full Unicode; formats 4 and 12, every offset,
 * segment and group count bounded by the bytes that are there), reads a subtable that several
 * encoding records share only once, and counts the Vietnamese code points
 * (vietnameseCodePointAt) that have no glyph in any of them. Every segment or group visited
 * counts against kMaxCmapLookupSteps over the whole check.
 *
 * @param cmap    the 'cmap' table (already inside the file)
 * @param size    its length in bytes
 * @param missing receives the number of Vietnamese code points without a glyph (on kFontOk)
 * @return kFontOk, or kFontBadCmap for a damaged table, no usable Unicode subtable, or a
 *         lookup that needs more than kMaxCmapLookupSteps steps
 */
FontFileError measureFontCmap(const unsigned char *cmap, std::size_t size, std::size_t *missing);

} // namespace core
} // namespace berryreader

#endif

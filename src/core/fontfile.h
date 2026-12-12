#ifndef BERRYREADER_CORE_FONTFILE_H
#define BERRYREADER_CORE_FONTFILE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Checks of an untrusted TrueType/OpenType file before it is stored as a custom font
// Every read is bounds-checked against the buffer.

#include <cstddef>

namespace berryreader {
namespace core {

/** A custom font file larger than this is refused [GUESS: tune on the device]. */
const std::size_t kMaxFontFileBytes = 16 * 1024 * 1024;

/** A table directory with more entries than this is refused (real fonts have 10 to 30). */
const unsigned kMaxFontTables = 64;

/**
 * Most segment and group visits the Vietnamese coverage check may make over all cmap
 * subtables together. A real font needs a few thousand (sorted subtables stop early); a file
 * that needs more is refused as kFontBadCmap, so a hostile cmap cannot make the check slow.
 */
const unsigned long kMaxCmapLookupSteps = 2000000UL;

/** Why a font file was refused. */
enum FontFileError {
    kFontOk,
    kFontTooSmall,          ///< Shorter than the 12-byte sfnt header.
    kFontTooLarge,          ///< Over kMaxFontFileBytes.
    kFontBadMagic,          ///< Not a TrueType or OpenType (CFF) sfnt.
    kFontCollection,        ///< A TrueType collection ('ttcf'): not supported.
    kFontWebFont,           ///< WOFF or WOFF2: not supported for import.
    kFontBadDirectory,      ///< Table count 0, over kMaxFontTables, or past the end of the file.
    kFontTableOutOfBounds,  ///< A table's offset and length leave the file.
    kFontBadTag,            ///< A table tag is not printable ASCII, or appears twice.
    kFontMissingTable,      ///< A table a renderer needs is missing (cmap, head, outlines...).
    kFontBadHead,           ///< The 'head' table is too short or has the wrong magic number.
    kFontBadCmap            ///< The 'cmap' table is damaged or has no usable Unicode subtable.
};

/** Outline flavour of a valid font. */
enum FontOutline {
    kOutlineTrueType,   ///< 'glyf' outlines (sfnt version 0x00010000 or 'true').
    kOutlineCff         ///< CFF outlines (sfnt version 'OTTO').
};

/** What checkFontFile found in a valid file. */
struct FontFileInfo {
    FontFileInfo() : outline(kOutlineTrueType), tableCount(0), coversVietnamese(false),
                     missingVietnamese(0) {}

    FontOutline outline;
    unsigned tableCount;
    /** Every code point of vietnameseCodePoints() has a glyph in the Unicode cmap. */
    bool coversVietnamese;
    /** How many of those code points have no glyph. */
    std::size_t missingVietnamese;
};

/**
 * Checks an untrusted font file held in memory: size, sfnt magic, table directory bounds,
 * unique printable tags, the tables a renderer needs ('cmap', 'head', 'hhea', 'hmtx',
 * 'maxp', 'name' and 'glyf' + 'loca' or 'CFF '/'CFF2'), the 'head' magic number, and a
 * usable Unicode cmap subtable (format 4 or 12). Then measures the Vietnamese coverage
 * (encoding records that point at the same subtable are read once; at most
 * kMaxCmapLookupSteps lookup steps in total, otherwise kFontBadCmap).
 * Nothing outside `data[0..size)` is ever read.
 *
 * @param info filled for a valid file (may be null)
 * @return kFontOk or the first reason the file is refused
 */
FontFileError checkFontFile(const unsigned char *data, std::size_t size, FontFileInfo *info);

/** Stable English name of an error, for the log ("ok", "too_small", ...). */
const char *fontFileErrorName(FontFileError error);

/**
 * Number of code points the Vietnamese check needs (183): the Vietnamese alphabet in both
 * cases (with A-breve, A/E/O-circumflex, D-stroke, O-horn and U-horn), every precomposed
 * toned vowel (Latin-1, Latin Extended-A and U+1EA0..U+1EF9) and the five combining tone
 * marks (U+0300, U+0301, U+0303, U+0309, U+0323).
 */
std::size_t vietnameseCodePointCount();

/** Entry `index` (0..vietnameseCodePointCount()-1) of that list; 0 outside it. */
unsigned long vietnameseCodePointAt(std::size_t index);

} // namespace core
} // namespace berryreader

#endif

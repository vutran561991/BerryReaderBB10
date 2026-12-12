#ifndef BERRYREADER_TESTS_FONTFIXTURE_H
#define BERRYREADER_TESTS_FONTFIXTURE_H

// Host tests only: builders of small sfnt (TrueType/OpenType) files for the core::fontfile
// tests (test_fontfile.cpp, test_fontcmap.cpp). Every builder returns the raw bytes.

#include <string>
#include <vector>

#include "core/fontfile.h"

namespace fontfixture {

typedef std::vector<unsigned char> Bytes;

/** Appends a big-endian 16-bit value. */
void put16(Bytes &b, unsigned v);
/** Appends a big-endian 32-bit value. */
void put32(Bytes &b, std::size_t v);
/** Overwrites four bytes at `at` with a big-endian 32-bit value. */
void set32(Bytes &b, std::size_t at, unsigned long v);

/** One table of a font: its tag and its bytes. */
struct Table {
    std::string tag;
    Bytes data;
};

/** A format 4 subtable with one segment per BMP code point (glyph = position + 1). */
Bytes format4(const std::vector<unsigned long> &points);
/** A format 12 subtable with one group per code point. */
Bytes format12(const std::vector<unsigned long> &points);
/** A cmap table with one subtable record (platform, encoding) for `subtable`. */
Bytes cmapTable(const Bytes &subtable, unsigned platform, unsigned encoding);
/** A 54-byte 'head' table with the magic number. */
Bytes headTable();
/** The code points of core::vietnameseCodePointAt, in order. */
std::vector<unsigned long> vietnamese();
/** The eight tables of a TrueType font with this cmap (others are 8 zero bytes). */
std::vector<Table> trueTypeTables(const Bytes &cmap);
/** An sfnt file: header, directory, then each table padded to 4 bytes. */
Bytes buildFont(unsigned long version, const std::vector<Table> &tables);
/** A valid TrueType font with full Vietnamese coverage (format 4). */
Bytes goodFont();
/** core::checkFontFile on `b`. */
berryreader::core::FontFileError check(const Bytes &b, berryreader::core::FontFileInfo *info = 0);
/** A four-character tag as its 32-bit value. */
unsigned long tag(const char *t);

} // namespace fontfixture

#endif

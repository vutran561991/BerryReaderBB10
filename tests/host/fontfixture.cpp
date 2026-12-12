#include "fontfixture.h"

using namespace berryreader::core;

namespace fontfixture {

void put16(Bytes &b, unsigned v)
{
    b.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
    b.push_back(static_cast<unsigned char>(v & 0xFF));
}

void put32(Bytes &b, std::size_t v)
{
    put16(b, static_cast<unsigned>((v >> 16) & 0xFFFF));
    put16(b, static_cast<unsigned>(v & 0xFFFF));
}

void set32(Bytes &b, std::size_t at, unsigned long v)
{
    b[at] = static_cast<unsigned char>((v >> 24) & 0xFF);
    b[at + 1] = static_cast<unsigned char>((v >> 16) & 0xFF);
    b[at + 2] = static_cast<unsigned char>((v >> 8) & 0xFF);
    b[at + 3] = static_cast<unsigned char>(v & 0xFF);
}

/** A format 4 subtable with one segment per BMP code point (glyph = position + 1). */
Bytes format4(const std::vector<unsigned long> &points)
{
    const unsigned segs = static_cast<unsigned>(points.size()) + 1;  // + the 0xFFFF end segment
    Bytes b;
    put16(b, 4);
    put16(b, 16 + 8 * segs);
    put16(b, 0);
    put16(b, segs * 2);
    put16(b, 0);
    put16(b, 0);
    put16(b, 0);
    for (std::size_t i = 0; i < points.size(); ++i) {
        put16(b, static_cast<unsigned>(points[i]));
    }
    put16(b, 0xFFFF);
    put16(b, 0);  // reservedPad
    for (std::size_t i = 0; i < points.size(); ++i) {
        put16(b, static_cast<unsigned>(points[i]));
    }
    put16(b, 0xFFFF);
    for (std::size_t i = 0; i < points.size(); ++i) {
        put16(b, static_cast<unsigned>((i + 1 - points[i]) & 0xFFFF));
    }
    put16(b, 1);
    for (unsigned i = 0; i < segs; ++i) {
        put16(b, 0);  // idRangeOffset
    }
    return b;
}

/** A format 12 subtable with one group per code point. */
Bytes format12(const std::vector<unsigned long> &points)
{
    Bytes b;
    put16(b, 12);
    put16(b, 0);
    put32(b, 16 + 12 * points.size());
    put32(b, 0);
    put32(b, points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        put32(b, points[i]);
        put32(b, points[i]);
        put32(b, i + 1);
    }
    return b;
}

/** A cmap table with one Windows subtable (encoding 1 for format 4, 10 for format 12). */
Bytes cmapTable(const Bytes &subtable, unsigned platform, unsigned encoding)
{
    Bytes b;
    put16(b, 0);
    put16(b, 1);
    put16(b, platform);
    put16(b, encoding);
    put32(b, 12);
    b.insert(b.end(), subtable.begin(), subtable.end());
    return b;
}

Bytes headTable()
{
    Bytes b(54, 0);
    set32(b, 12, 0x5F0F3CF5UL);
    return b;
}

std::vector<unsigned long> vietnamese()
{
    std::vector<unsigned long> points;
    for (std::size_t i = 0; i < vietnameseCodePointCount(); ++i) {
        points.push_back(vietnameseCodePointAt(i));
    }
    return points;
}

std::vector<Table> trueTypeTables(const Bytes &cmap)
{
    const char *const tags[] = { "cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "name" };
    std::vector<Table> tables;
    for (unsigned i = 0; i < 8; ++i) {
        Table t;
        t.tag = tags[i];
        t.data = std::string(tags[i]) == "cmap" ? cmap
               : std::string(tags[i]) == "head" ? headTable() : Bytes(8, 0);
        tables.push_back(t);
    }
    return tables;
}

/** An sfnt file: header, directory, then each table padded to 4 bytes. */
Bytes buildFont(unsigned long version, const std::vector<Table> &tables)
{
    Bytes b;
    put32(b, version);
    put16(b, static_cast<unsigned>(tables.size()));
    put16(b, 0);
    put16(b, 0);
    put16(b, 0);
    std::size_t offset = 12 + 16 * tables.size();
    for (std::size_t i = 0; i < tables.size(); ++i) {
        for (std::size_t k = 0; k < 4; ++k) {
            b.push_back(static_cast<unsigned char>(k < tables[i].tag.size() ? tables[i].tag[k] : ' '));
        }
        put32(b, 0);
        put32(b, offset);
        put32(b, tables[i].data.size());
        offset += (tables[i].data.size() + 3) / 4 * 4;
    }
    for (std::size_t i = 0; i < tables.size(); ++i) {
        b.insert(b.end(), tables[i].data.begin(), tables[i].data.end());
        while (b.size() % 4 != 0) {
            b.push_back(0);
        }
    }
    return b;
}

Bytes goodFont()
{
    return buildFont(0x00010000UL, trueTypeTables(cmapTable(format4(vietnamese()), 3, 1)));
}

FontFileError check(const Bytes &b, FontFileInfo *info)
{
    return checkFontFile(b.empty() ? 0 : &b[0], b.size(), info);
}

unsigned long tag(const char *t)
{
    return (static_cast<unsigned long>(t[0]) << 24) | (static_cast<unsigned long>(t[1]) << 16) |
           (static_cast<unsigned long>(t[2]) << 8) | static_cast<unsigned long>(t[3]);
}

} // namespace fontfixture

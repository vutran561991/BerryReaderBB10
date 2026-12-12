#include "fontfile.h"

#include "fontbytes.h"
#include "fontcmap.h"

namespace berryreader {
namespace core {

namespace {

using fontbytes::fits;
using fontbytes::read16;
using fontbytes::read32;

const std::size_t kHeaderBytes = 12;
const std::size_t kDirectoryEntryBytes = 16;
const unsigned long kHeadMagic = 0x5F0F3CF5UL;

/** Code points outside the U+1EA0..U+1EF9 block (see vietnameseCodePointCount). */
const unsigned long kVietnameseSingles[] = {
    // A..Y of the Vietnamese alphabet (no F, J, W, Z), upper then lower case.
    0x41, 0x42, 0x43, 0x44, 0x45, 0x47, 0x48, 0x49, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x50,
    0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x58, 0x59,
    0x61, 0x62, 0x63, 0x64, 0x65, 0x67, 0x68, 0x69, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70,
    0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x78, 0x79,
    // Latin-1 toned and circumflex vowels.
    0xC0, 0xC1, 0xC2, 0xC3, 0xC8, 0xC9, 0xCA, 0xCC, 0xCD, 0xD2, 0xD3, 0xD4, 0xD5, 0xD9,
    0xDA, 0xDD,
    0xE0, 0xE1, 0xE2, 0xE3, 0xE8, 0xE9, 0xEA, 0xEC, 0xED, 0xF2, 0xF3, 0xF4, 0xF5, 0xF9,
    0xFA, 0xFD,
    // A-breve, D-stroke, I/U-tilde, O-horn, U-horn.
    0x102, 0x103, 0x110, 0x111, 0x128, 0x129, 0x168, 0x169, 0x1A0, 0x1A1, 0x1AF, 0x1B0,
    // Combining grave, acute, tilde, hook above, dot below.
    0x300, 0x301, 0x303, 0x309, 0x323
};
const std::size_t kSingleCount = sizeof(kVietnameseSingles) / sizeof(kVietnameseSingles[0]);
const unsigned long kBlockFirst = 0x1EA0;
const unsigned long kBlockLast = 0x1EF9;

struct Table {
    unsigned long tag;
    std::size_t offset;
    std::size_t length;
};

unsigned long tagOf(const char *text)
{
    return read32(reinterpret_cast<const unsigned char *>(text));
}

/** A table of the directory by tag, or null. */
const Table *findTable(const Table *tables, unsigned count, const char *tag)
{
    const unsigned long wanted = tagOf(tag);
    for (unsigned i = 0; i < count; ++i) {
        if (tables[i].tag == wanted) {
            return &tables[i];
        }
    }
    return 0;
}

FontFileError checkMagic(unsigned long version, FontOutline *outline)
{
    if (version == 0x00010000UL || version == tagOf("true")) {
        *outline = kOutlineTrueType;
        return kFontOk;
    }
    if (version == tagOf("OTTO")) {
        *outline = kOutlineCff;
        return kFontOk;
    }
    if (version == tagOf("ttcf")) {
        return kFontCollection;
    }
    if (version == tagOf("wOFF") || version == tagOf("wOF2")) {
        return kFontWebFont;
    }
    return kFontBadMagic;
}

bool isPrintableTag(unsigned long tag)
{
    for (int shift = 24; shift >= 0; shift -= 8) {
        const unsigned long c = (tag >> shift) & 0xFF;
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
    }
    return true;
}

/** Reads and checks the table directory into `tables`. */
FontFileError readDirectory(const unsigned char *data, std::size_t size, unsigned count,
                            Table *tables)
{
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *entry = data + kHeaderBytes + kDirectoryEntryBytes * i;
        Table table;
        table.tag = read32(entry);
        table.offset = read32(entry + 8);
        table.length = read32(entry + 12);
        if (!isPrintableTag(table.tag)) {
            return kFontBadTag;
        }
        for (unsigned k = 0; k < i; ++k) {
            if (tables[k].tag == table.tag) {
                return kFontBadTag;
            }
        }
        if (!fits(table.offset, table.length, size)) {
            return kFontTableOutOfBounds;
        }
        tables[i] = table;
    }
    return kFontOk;
}

FontFileError checkRequiredTables(const Table *tables, unsigned count, FontOutline outline)
{
    const char *const required[] = { "cmap", "head", "hhea", "hmtx", "maxp", "name" };
    for (unsigned i = 0; i < sizeof(required) / sizeof(required[0]); ++i) {
        if (!findTable(tables, count, required[i])) {
            return kFontMissingTable;
        }
    }
    const bool outlines = outline == kOutlineTrueType
        ? findTable(tables, count, "glyf") && findTable(tables, count, "loca")
        : findTable(tables, count, "CFF ") || findTable(tables, count, "CFF2");
    return outlines ? kFontOk : kFontMissingTable;
}

} // namespace

std::size_t vietnameseCodePointCount()
{
    return kSingleCount + (kBlockLast - kBlockFirst + 1);
}

unsigned long vietnameseCodePointAt(std::size_t index)
{
    if (index < kSingleCount) {
        return kVietnameseSingles[index];
    }
    if (index < vietnameseCodePointCount()) {
        return kBlockFirst + static_cast<unsigned long>(index - kSingleCount);
    }
    return 0;
}

FontFileError checkFontFile(const unsigned char *data, std::size_t size, FontFileInfo *info)
{
    if (data == 0 || size < kHeaderBytes) {
        return kFontTooSmall;
    }
    if (size > kMaxFontFileBytes) {
        return kFontTooLarge;
    }
    FontOutline outline = kOutlineTrueType;
    const FontFileError magic = checkMagic(read32(data), &outline);
    if (magic != kFontOk) {
        return magic;
    }
    const unsigned count = read16(data + 4);
    if (count == 0 || count > kMaxFontTables ||
        !fits(kHeaderBytes, kDirectoryEntryBytes * count, size)) {
        return kFontBadDirectory;
    }
    Table tables[kMaxFontTables];
    FontFileError error = readDirectory(data, size, count, tables);
    if (error == kFontOk) {
        error = checkRequiredTables(tables, count, outline);
    }
    if (error != kFontOk) {
        return error;
    }
    const Table *head = findTable(tables, count, "head");
    if (head->length < 54 || read32(data + head->offset + 12) != kHeadMagic) {
        return kFontBadHead;
    }
    const Table *cmap = findTable(tables, count, "cmap");
    std::size_t missing = 0;
    error = measureFontCmap(data + cmap->offset, cmap->length, &missing);
    if (error != kFontOk) {
        return error;
    }
    if (info) {
        info->outline = outline;
        info->tableCount = count;
        info->missingVietnamese = missing;
        info->coversVietnamese = missing == 0;
    }
    return kFontOk;
}

const char *fontFileErrorName(FontFileError error)
{
    switch (error) {
    case kFontOk: return "ok";
    case kFontTooSmall: return "too_small";
    case kFontTooLarge: return "too_large";
    case kFontBadMagic: return "bad_magic";
    case kFontCollection: return "collection";
    case kFontWebFont: return "web_font";
    case kFontBadDirectory: return "bad_directory";
    case kFontTableOutOfBounds: return "table_out_of_bounds";
    case kFontBadTag: return "bad_tag";
    case kFontMissingTable: return "missing_table";
    case kFontBadHead: return "bad_head";
    case kFontBadCmap: return "bad_cmap";
    }
    return "unknown";
}

} // namespace core
} // namespace berryreader

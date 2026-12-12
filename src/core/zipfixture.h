#ifndef BERRYREADER_CORE_ZIPFIXTURE_H
#define BERRYREADER_CORE_ZIPFIXTURE_H

// Test support (host tests and the debug-only self-test): standard C++03 plus zlib.
// Builds small ZIP archives in memory, so no binary fixture is committed and no large
// file is ever stored: a "huge" entry is generated zeros that deflate to a few KB.

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** One entry of a generated archive. */
struct ZipFixtureEntry {
    /** A deflated regular file with `content`, made on a Unix host (mode 0644). */
    ZipFixtureEntry(const std::string &name, const std::string &content);

    std::string name;
    std::string content;
    /** When > 0, the content is this many zero bytes, generated in chunks (deflate only). */
    unsigned long zeroBytes;
    bool deflate;                  ///< false = stored (method 0).
    bool lieAboutSize;             ///< Write `declaredSize` instead of the real size.
    unsigned long declaredSize;
    bool corruptCrc;               ///< Write a wrong CRC-32.
    unsigned long versionMadeBy;   ///< 0x031E (Unix, 3.0) by default.
    unsigned long externalAttributes;
    unsigned long flags;           ///< General purpose bit flag (bit 0 = encrypted).
};

/** Builds a ZIP archive (local headers, data, central directory, end record). */
std::string buildZipFixture(const std::vector<ZipFixtureEntry> &entries);

/** Unix mode in the external attributes: a symbolic link (0120777). */
unsigned long zipSymlinkAttributes();

/** Minimal EPUB 2 (OPF 2.0 with NCX); English and Vietnamese sample text written for tests. */
std::string epub2Fixture();
/** Minimal EPUB 3 (package 3.0 with a nav document and an image folder). */
std::string epub3Fixture();
/** EPUB 3 whose encryption.xml lists only IDPF and Adobe font obfuscation: accepted. */
std::string fontObfuscatedEpubFixture();
/** EPUB 2 whose encryption.xml encrypts a chapter with AES (DRM): refused. */
std::string drmEpubFixture();
/** A chapter plus "../evil.txt": refused as zip-slip. */
std::string zipSlipFixture();
/** A chapter plus "/tmp/evil.txt": refused as an absolute path. */
std::string absolutePathFixture();
/** 10 MB of zeros deflated to about 10 KB (ratio about 1000:1): refused as a bomb. */
std::string zipBombFixture();
/** One entry of 21 MB of zeros with an honest header: refused as too large. */
std::string hugeEntryFixture();
/** 21 MB of zeros whose headers claim 1,000 bytes: refused as corrupt. */
std::string lyingHeaderFixture();
/** An EPUB whose second file has a wrong CRC, after one good file: refused mid-way. */
std::string corruptSecondEntryFixture();

} // namespace core
} // namespace berryreader

#endif

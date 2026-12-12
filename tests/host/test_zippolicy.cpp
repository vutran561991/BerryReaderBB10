#include "doctest.h"

#include <string>

#include "core/zippolicy.h"

using namespace berryreader::core;

namespace {

ZipError nameError(const std::string &raw)
{
    std::string path;
    bool directory = false;
    return checkEntryName(raw, &path, &directory);
}

ZipEntryHeader fileHeader(const std::string &name, unsigned long long size,
                          unsigned long long compressed)
{
    ZipEntryHeader header;
    header.name = name;
    header.versionMadeBy = (3UL << 8) | 30;
    header.externalAttributes = 0100644UL << 16;
    header.method = 8;
    header.uncompressedSize = size;
    header.compressedSize = compressed;
    return header;
}

ZipError addOne(ZipScan *scan, const ZipEntryHeader &header)
{
    std::string path;
    bool directory = false;
    return scan->add(header, &path, &directory);
}

} // namespace

TEST_CASE("default limits are the safe extraction limits")
{
    const ZipLimits limits;
    CHECK(limits.maxEntries == 5000);
    CHECK(limits.maxTotalBytes == 200ULL * 1024 * 1024);
    CHECK(limits.maxEntryBytes == 20ULL * 1024 * 1024);
    CHECK(limits.maxRatio == 100);
    CHECK(limits.ratioFloorBytes == 64 * 1024);
}

TEST_CASE("safe entry names give a relative path")
{
    std::string path;
    bool directory = true;
    CHECK(checkEntryName("OEBPS/Text/chapter 1.xhtml", &path, &directory) == kZipOk);
    CHECK(path == "OEBPS/Text/chapter 1.xhtml");
    CHECK_FALSE(directory);
    CHECK(checkEntryName("META-INF/", &path, &directory) == kZipOk);
    CHECK(path == "META-INF");
    CHECK(directory);
    CHECK(checkEntryName("mimetype", &path, &directory) == kZipOk);
    // Vietnamese UTF-8 and dots inside a component are fine.
    CHECK(checkEntryName("EPUB/Ch\xc6\xb0\xc6\xa1ng..1.xhtml", &path, &directory) == kZipOk);
    CHECK(checkEntryName(".hidden/a", &path, &directory) == kZipOk);
}

TEST_CASE("zip-slip, absolute, drive and backslash names are refused")
{
    CHECK(nameError("") == kZipErrorUnsafePath);
    CHECK(nameError("/") == kZipErrorUnsafePath);
    CHECK(nameError("../evil.txt") == kZipErrorUnsafePath);
    CHECK(nameError("OEBPS/../../evil.txt") == kZipErrorUnsafePath);
    CHECK(nameError("OEBPS/..") == kZipErrorUnsafePath);
    CHECK(nameError("./a") == kZipErrorUnsafePath);
    CHECK(nameError("a//b") == kZipErrorUnsafePath);
    CHECK(nameError("a/") == kZipOk);
    CHECK(nameError("a//") == kZipErrorUnsafePath);
    CHECK(nameError("/etc/passwd") == kZipErrorUnsafePath);
    CHECK(nameError("C:/Windows/evil") == kZipErrorUnsafePath);
    CHECK(nameError("C:evil") == kZipErrorUnsafePath);
    CHECK(nameError("..\\evil.txt") == kZipErrorUnsafePath);
    CHECK(nameError("a\\b") == kZipErrorUnsafePath);
    CHECK(nameError("\\\\server\\share") == kZipErrorUnsafePath);
}

TEST_CASE("control, forbidden and non-UTF-8 bytes are refused")
{
    CHECK(nameError(std::string("a\0b", 3)) == kZipErrorUnsafePath);
    CHECK(nameError("a\nb") == kZipErrorUnsafePath);
    CHECK(nameError("a\x7f") == kZipErrorUnsafePath);
    const char *forbidden[] = { "a\"b", "a*b", "a<b", "a>b", "a?b", "a|b", "a:b" };
    for (int i = 0; i < 7; ++i) {
        CHECK(nameError(forbidden[i]) == kZipErrorUnsafePath);
    }
    CHECK(nameError("caf\xe9") == kZipErrorUnsafePath);          // Latin-1, not UTF-8
    CHECK(nameError("\xc0\xaf") == kZipErrorUnsafePath);         // overlong '/'
    CHECK(nameError("\xed\xa0\x80") == kZipErrorUnsafePath);     // UTF-16 surrogate
    CHECK(nameError("\xf4\x90\x80\x80") == kZipErrorUnsafePath); // above U+10FFFF
    CHECK(nameError("\xe1\xba") == kZipErrorUnsafePath);         // truncated sequence
    CHECK(nameError("\xe1\x41\x41") == kZipErrorUnsafePath);     // bad continuation
    CHECK(nameError("\xff") == kZipErrorUnsafePath);
    CHECK(nameError("\xf0\x9f\x93\x96.txt") == kZipOk);          // 4-byte character
}

TEST_CASE("over-long names and components are refused")
{
    CHECK(nameError(std::string(255, 'a')) == kZipOk);
    CHECK(nameError(std::string(256, 'a')) == kZipErrorUnsafePath);
    std::string longPath;
    for (int i = 0; i < 60; ++i) {
        longPath += "abcdefghi/";
    }
    longPath += "x";
    CHECK(longPath.size() > kZipMaxNameBytes);
    CHECK(nameError(longPath) == kZipErrorUnsafePath);
}

TEST_CASE("symlinks and special files are refused by their Unix mode")
{
    bool directory = false;
    CHECK(checkEntryType((3UL << 8) | 30, 0120777UL << 16, &directory) == kZipErrorSpecialFile);
    CHECK(checkEntryType((19UL << 8) | 30, 0120755UL << 16, &directory) == kZipErrorSpecialFile);
    CHECK(checkEntryType((3UL << 8), 0020644UL << 16, &directory) == kZipErrorSpecialFile);
    CHECK(checkEntryType((3UL << 8), 0010644UL << 16, &directory) == kZipErrorSpecialFile);
    CHECK(checkEntryType((3UL << 8), 0100644UL << 16, &directory) == kZipOk);
    CHECK_FALSE(directory);
    CHECK(checkEntryType((3UL << 8), 0, &directory) == kZipOk);
    CHECK(checkEntryType((3UL << 8), 0040755UL << 16, &directory) == kZipOk);
    CHECK(directory);
    // An MS-DOS host stores no Unix type; the high bits mean nothing there.
    directory = false;
    CHECK(checkEntryType(20, 0120777UL << 16, &directory) == kZipOk);
    CHECK_FALSE(directory);
    CHECK(checkEntryType(20, 0x10, &directory) == kZipOk);
    CHECK(directory);
}

TEST_CASE("compression ratio: floor, boundary, zero compressed size, disabled")
{
    const ZipLimits limits;
    CHECK_FALSE(exceedsRatio(64 * 1024, 1, limits));
    CHECK(exceedsRatio(64 * 1024 + 1, 1, limits));
    CHECK(exceedsRatio(100000, 0, limits));
    CHECK_FALSE(exceedsRatio(100000, 1000, limits));
    CHECK(exceedsRatio(100001, 1000, limits));
    CHECK_FALSE(exceedsRatio(1000000, 10000, limits));
    CHECK(exceedsRatio(1000099, 10000, limits));
    CHECK(exceedsRatio(18446744073709551615ULL, 1000, limits));
    ZipLimits off;
    off.maxRatio = 0;
    CHECK_FALSE(exceedsRatio(100000000, 1, off));
}

TEST_CASE("names for the log are printable and short")
{
    CHECK(zipNameForLog("OEBPS/a.xhtml") == "OEBPS/a.xhtml");
    CHECK(zipNameForLog("a\nb\xc3\xa9") == "a?b??");
    CHECK(zipNameForLog(std::string(200, 'x')).size() == 80);
    CHECK(foldAsciiCase("OEBPS/Ch\xc3\x89.XHTML") == "oebps/ch\xc3\x89.xhtml");
}

TEST_CASE("scan accepts a normal archive and sums the declared sizes")
{
    ZipScan scan((ZipLimits()));
    std::string path;
    bool directory = true;
    CHECK(scan.add(fileHeader("mimetype", 20, 20), &path, &directory) == kZipOk);
    CHECK(path == "mimetype");
    CHECK_FALSE(directory);
    ZipEntryHeader folder = fileHeader("OEBPS/", 0, 2);
    folder.externalAttributes = 0040755UL << 16;
    CHECK(scan.add(folder, &path, &directory) == kZipOk);
    CHECK(directory);
    CHECK(scan.add(fileHeader("OEBPS/a.xhtml", 5000, 1000), &path, &directory) == kZipOk);
    // The same folder again is harmless.
    CHECK(scan.add(folder, &path, &directory) == kZipOk);
    CHECK(scan.entries() == 4);
    CHECK(scan.totalBytes() == 5020);
}

TEST_CASE("scan refuses entry count, entry size, ratio and total over the limits")
{
    ZipScan count((ZipLimits()));
    for (int i = 0; i < 5000; ++i) {
        REQUIRE(addOne(&count, fileHeader("f" + std::string(1, char('a' + i % 26)) +
                                          std::string(i / 26 + 1, 'x'), 1, 1)) == kZipOk);
    }
    CHECK(addOne(&count, fileHeader("one-more", 1, 1)) == kZipErrorTooManyEntries);

    ZipScan size((ZipLimits()));
    CHECK(addOne(&size, fileHeader("max", 20ULL * 1024 * 1024, 1024 * 1024)) == kZipOk);
    CHECK(addOne(&size, fileHeader("over", 20ULL * 1024 * 1024 + 1, 1024 * 1024)) ==
          kZipErrorEntryTooLarge);

    ZipScan ratio((ZipLimits()));
    CHECK(addOne(&ratio, fileHeader("bomb", 10ULL * 1024 * 1024, 10 * 1024)) == kZipErrorRatio);

    ZipScan total((ZipLimits()));
    for (int i = 0; i < 10; ++i) {
        REQUIRE(addOne(&total, fileHeader("part" + std::string(1, char('0' + i)),
                                          20ULL * 1024 * 1024, 1024 * 1024)) == kZipOk);
    }
    CHECK(total.totalBytes() == 200ULL * 1024 * 1024);
    CHECK(addOne(&total, fileHeader("last", 1, 1)) == kZipErrorTotalTooLarge);
}

TEST_CASE("scan refuses encryption, unknown methods, symlinks and bad directory entries")
{
    ZipScan scan((ZipLimits()));
    ZipEntryHeader encrypted = fileHeader("a", 10, 10);
    encrypted.flags = 0x0001;
    CHECK(addOne(&scan, encrypted) == kZipErrorEncrypted);
    ZipEntryHeader strong = fileHeader("b", 10, 10);
    strong.flags = 0x0040;
    CHECK(addOne(&scan, strong) == kZipErrorEncrypted);
    ZipEntryHeader bzip = fileHeader("c", 10, 10);
    bzip.method = 12;
    CHECK(addOne(&scan, bzip) == kZipErrorUnsupportedMethod);
    ZipEntryHeader stored = fileHeader("d", 10, 10);
    stored.method = 0;
    CHECK(addOne(&scan, stored) == kZipOk);
    ZipEntryHeader link = fileHeader("e", 10, 10);
    link.externalAttributes = 0120777UL << 16;
    CHECK(addOne(&scan, link) == kZipErrorSpecialFile);
    ZipEntryHeader fatDirectory = fileHeader("f/", 10, 10);
    CHECK(addOne(&scan, fatDirectory) == kZipErrorCorrupt);
    CHECK(addOne(&scan, fileHeader("../g", 1, 1)) == kZipErrorUnsafePath);
}

TEST_CASE("scan refuses duplicates, ASCII case-insensitively, and file/folder clashes")
{
    ZipScan scan((ZipLimits()));
    CHECK(addOne(&scan, fileHeader("OEBPS/a.xhtml", 1, 1)) == kZipOk);
    CHECK(addOne(&scan, fileHeader("OEBPS/a.xhtml", 1, 1)) == kZipErrorDuplicate);
    CHECK(addOne(&scan, fileHeader("oebps/A.XHTML", 1, 1)) == kZipErrorDuplicate);
    // A file named like an existing folder, and a folder below an existing file.
    CHECK(addOne(&scan, fileHeader("OEBPS", 1, 1)) == kZipErrorDuplicate);
    CHECK(addOne(&scan, fileHeader("OEBPS/a.xhtml/b", 1, 1)) == kZipErrorDuplicate);
    ZipEntryHeader folder = fileHeader("oebps/A.xhtml/", 0, 2);
    CHECK(addOne(&scan, folder) == kZipErrorDuplicate);
    // Non-ASCII letters are compared exactly (no Unicode case folding).
    CHECK(addOne(&scan, fileHeader("\xc3\x89.txt", 1, 1)) == kZipOk);
    CHECK(addOne(&scan, fileHeader("\xc3\xa9.txt", 1, 1)) == kZipOk);
}

TEST_CASE("meter enforces the limits on the bytes actually produced")
{
    ZipLimits limits;
    limits.maxEntryBytes = 1000;
    limits.maxTotalBytes = 1500;
    limits.ratioFloorBytes = 100;
    limits.maxRatio = 10;

    ZipMeter entry(limits);
    entry.beginEntry(500, 2000);
    CHECK(entry.add(1000) == kZipOk);
    CHECK(entry.add(1) == kZipErrorEntryTooLarge);

    ZipMeter total(limits);
    total.beginEntry(500, 900);
    CHECK(total.add(900) == kZipOk);
    CHECK(total.endEntry() == kZipOk);
    total.beginEntry(500, 900);
    CHECK(total.add(600) == kZipOk);
    CHECK(total.add(1) == kZipErrorTotalTooLarge);
    CHECK(total.totalBytes() == 1501);

    ZipMeter ratio(limits);
    ratio.beginEntry(10, 1000);
    CHECK(ratio.add(100) == kZipOk);
    CHECK(ratio.add(1) == kZipErrorRatio);

    // A header that understates the size: more bytes than declared are corrupt.
    ZipMeter liar(limits);
    liar.beginEntry(500, 50);
    CHECK(liar.add(50) == kZipOk);
    CHECK(liar.add(1) == kZipErrorCorrupt);

    // A stream that ends early.
    ZipMeter shorter(limits);
    shorter.beginEntry(500, 50);
    CHECK(shorter.add(49) == kZipOk);
    CHECK(shorter.endEntry() == kZipErrorCorrupt);
    CHECK(shorter.entryBytes() == 49);
}

TEST_CASE("every error code has a stable name")
{
    CHECK(std::string(zipErrorName(kZipOk)) == "ok");
    CHECK(std::string(zipErrorName(kZipErrorOpen)) == "open");
    CHECK(std::string(zipErrorName(kZipErrorTooManyEntries)) == "too_many_entries");
    CHECK(std::string(zipErrorName(kZipErrorTotalTooLarge)) == "total_too_large");
    CHECK(std::string(zipErrorName(kZipErrorEntryTooLarge)) == "entry_too_large");
    CHECK(std::string(zipErrorName(kZipErrorRatio)) == "ratio");
    CHECK(std::string(zipErrorName(kZipErrorUnsafePath)) == "unsafe_path");
    CHECK(std::string(zipErrorName(kZipErrorDuplicate)) == "duplicate");
    CHECK(std::string(zipErrorName(kZipErrorSpecialFile)) == "special_file");
    CHECK(std::string(zipErrorName(kZipErrorEncrypted)) == "encrypted");
    CHECK(std::string(zipErrorName(kZipErrorUnsupportedMethod)) == "unsupported_method");
    CHECK(std::string(zipErrorName(kZipErrorCorrupt)) == "corrupt");
    CHECK(std::string(zipErrorName(kZipErrorDrm)) == "drm");
    CHECK(std::string(zipErrorName(kZipErrorWrite)) == "write");
    CHECK(std::string(zipErrorName(kZipErrorCancelled)) == "cancelled");
    CHECK(std::string(zipErrorName(kZipErrorThread)) == "wrong_thread");
    CHECK(std::string(zipErrorName(static_cast<ZipError>(99))) == "unknown");
}

#include "doctest.h"

#include <string>

#include "core/importpolicy.h"

using namespace berryreader::core;

TEST_CASE("required free space adds a 20 percent margin, rounded up")
{
    CHECK(requiredFreeBytes(0) == 0);
    CHECK(requiredFreeBytes(1) == 2);
    CHECK(requiredFreeBytes(5) == 6);
    CHECK(requiredFreeBytes(100) == 120);
    CHECK(requiredFreeBytes(101) == 122);
    CHECK(requiredFreeBytes(50LL * 1024 * 1024) == 60LL * 1024 * 1024 + 0);
    CHECK(requiredFreeBytes(-1) == -1);
    // A size near the top of the range must not overflow into a negative value.
    CHECK(requiredFreeBytes(7000000000000000000LL) > 7000000000000000000LL);
}

TEST_CASE("free space decision: enough, too little, boundary, unknown")
{
    CHECK(checkFreeSpace(100, 120) == kSpaceOk);
    CHECK(checkFreeSpace(100, 119) == kSpaceTooLittle);
    CHECK(checkFreeSpace(100, 1000000) == kSpaceOk);
    CHECK(checkFreeSpace(100, 0) == kSpaceTooLittle);
    CHECK(checkFreeSpace(100, -1) == kSpaceUnknown);
    CHECK(checkFreeSpace(-5, 1000) == kSpaceTooLittle);
}

TEST_CASE("progress percent is clamped and safe for an empty total")
{
    CHECK(progressPercent(0, 100) == 0);
    CHECK(progressPercent(1, 100) == 1);
    CHECK(progressPercent(99, 100) == 99);
    CHECK(progressPercent(100, 100) == 100);
    CHECK(progressPercent(150, 100) == 100);
    CHECK(progressPercent(65536, 50LL * 1024 * 1024) == 0);
    CHECK(progressPercent(25LL * 1024 * 1024, 50LL * 1024 * 1024) == 50);
    CHECK(progressPercent(10, 0) == 0);
    CHECK(progressPercent(10, -3) == 0);
    CHECK(progressPercent(-10, 100) == 0);
}

TEST_CASE("hex formatting is lower case, two digits per byte")
{
    const unsigned char bytes[] = { 0x00, 0x0f, 0xa5, 0xff, 0x10 };
    CHECK(toHex(bytes, 5) == "000fa5ff10");
    CHECK(toHex(bytes, 0).empty());
    unsigned char digest[32];
    for (int i = 0; i < 32; ++i) {
        digest[i] = static_cast<unsigned char>(i * 8);
    }
    CHECK(toHex(digest, 32).size() == 64);
}

TEST_CASE("book format comes from a supported extension only")
{
    CHECK(bookFormatForName("Truyen.epub") == "epub");
    CHECK(bookFormatForName("NOTES.TXT") == "txt");
    CHECK(bookFormatForName("a.Mobi") == "mobi");
    CHECK(bookFormatForName("old.prc") == "prc");
    CHECK(bookFormatForName("kindle.azw3") == "azw3");
    CHECK(bookFormatForName("/accounts/1000/shared/documents/x.epub") == "epub");
    CHECK(bookFormatForName("C:\\books\\y.txt") == "txt");
    CHECK(bookFormatForName("archive.zip").empty());
    CHECK(bookFormatForName("noextension").empty());
    CHECK(bookFormatForName(".epub").empty());
    CHECK(bookFormatForName("trailingdot.").empty());
    CHECK(bookFormatForName("folder.epub/file").empty());
    CHECK(bookFormatForName("").empty());
}

TEST_CASE("file names are reduced to one safe path component")
{
    CHECK(sanitizeFileName("book.epub") == "book.epub");
    CHECK(sanitizeFileName("/accounts/1000/shared/documents/My Book.epub") == "My Book.epub");
    CHECK(sanitizeFileName("..\\..\\evil.epub") == "evil.epub");
    CHECK(sanitizeFileName("../../etc/passwd") == "passwd");
    CHECK(sanitizeFileName("a:b*c?d\"e<f>g|h.txt") == "a_b_c_d_e_f_g_h.txt");
    CHECK(sanitizeFileName(std::string("tab\there\x01.epub")) == "tab_here_.epub");
    CHECK(sanitizeFileName("  .hidden.epub. ") == "hidden.epub");
    CHECK(sanitizeFileName("..") == "book");
    CHECK(sanitizeFileName("") == "book");
    CHECK(sanitizeFileName("dir/") == "book");
    CHECK(sanitizeFileName(".epub") == "epub");
    CHECK(sanitizeFileName("...txt") == "txt");
    CHECK(sanitizeFileName(" .epub") == "epub");
    CHECK(sanitizeFileName("name. .epub") == "name.epub");
    CHECK(sanitizeFileName("x.verylongextension") == "x.verylongextension");
    // UTF-8 (Vietnamese) is kept as it is.
    const std::string viet = "Truy\xe1\xbb\x87n Ki\xe1\xbb\x81u.epub";
    CHECK(sanitizeFileName(viet) == viet);
}

TEST_CASE("long file names are cut on a UTF-8 boundary and keep the extension")
{
    std::string stem;
    for (int i = 0; i < 60; ++i) {
        stem += "\xe1\xbb\x87"; // three-byte character
    }
    const std::string cut = sanitizeFileName(stem + ".epub");
    CHECK(cut.size() <= kMaxStoredNameBytes);
    CHECK(cut.substr(cut.size() - 5) == ".epub");
    // 95 bytes are left for the stem: 31 whole characters (93 bytes).
    CHECK(cut.size() == 93 + 5);

    const std::string ascii(300, 'a');
    const std::string longAscii = sanitizeFileName(ascii + ".txt");
    CHECK(longAscii.size() == kMaxStoredNameBytes);
    CHECK(longAscii.substr(longAscii.size() - 4) == ".txt");

    // A long extension is not kept as one; the whole name is shortened.
    const std::string longExt = sanitizeFileName("a." + ascii);
    CHECK(longExt.size() == kMaxStoredNameBytes);
    CHECK(longExt.substr(0, 2) == "a.");

    // Leading dots and spaces go before the length check; trailing ones after the cut.
    CHECK(sanitizeFileName(" " + std::string(200, '.') + "y.epub") == "y.epub");
    const std::string spaced = sanitizeFileName("z" + std::string(200, ' ') + "w.epub");
    CHECK(spaced == "z.epub");
}

TEST_CASE("book ids must be plain UUID text")
{
    CHECK(isValidBookId("0f8fad5b-d9cb-469f-a165-70867728950e"));
    CHECK(isValidBookId("0F8FAD5B-D9CB-469F-A165-70867728950E"));
    CHECK(!isValidBookId("{0f8fad5b-d9cb-469f-a165-70867728950e}"));
    CHECK(!isValidBookId("0f8fad5b-d9cb-469f-a165-70867728950"));
    CHECK(!isValidBookId("0f8fad5b-d9cb-469f-a165-70867728950ex"));
    CHECK(!isValidBookId("0f8fad5bxd9cb-469f-a165-70867728950e"));
    CHECK(!isValidBookId("0f8fad5b-d9cb-469f-a165-7086772895/e"));
    CHECK(!isValidBookId("../../../../../../../../../../../.."));
    CHECK(!isValidBookId("g f8fad5-d9cb-469f-a165-70867728950e"));
    CHECK(!isValidBookId(""));
}

TEST_CASE("storage paths are built only from valid ids")
{
    const std::string id = "0f8fad5b-d9cb-469f-a165-70867728950e";
    CHECK(bookFolderPath(id) == "library/" + id);
    CHECK(originalFolderPath(id) == "library/" + id + "/original");
    CHECK(stagingFolderPath(id) == "tmp/import-" + id);
    CHECK(bookFolderPath("..").empty());
    CHECK(originalFolderPath("../x").empty());
    CHECK(stagingFolderPath("").empty());
    CHECK(extractFolderPath(id) == "tmp/extract-" + id);
    CHECK(extractFolderPath("../x").empty());
    CHECK(coverFolderPath(id) == "covers/" + id);
    CHECK(coverFolderPath("../x").empty());
    CHECK(coverFolderPath("").empty());
    CHECK(contentFolderPath(id) == "library/" + id + "/content");
    CHECK(contentFolderPath("../x").empty());
    CHECK(contentStagingFolderPath(id) == "tmp/content-" + id);
    CHECK(contentStagingFolderPath("").empty());
}

TEST_CASE("every import error has a stable log name")
{
    CHECK(std::string(importErrorName(kImportErrorNone)) == "none");
    CHECK(std::string(importErrorName(kImportErrorSourceUnreadable)) == "source_unreadable");
    CHECK(std::string(importErrorName(kImportErrorSourceEmpty)) == "source_empty");
    CHECK(std::string(importErrorName(kImportErrorUnsupportedFormat)) == "unsupported_format");
    CHECK(std::string(importErrorName(kImportErrorNoSpace)) == "no_space");
    CHECK(std::string(importErrorName(kImportErrorCopy)) == "copy_failed");
    CHECK(std::string(importErrorName(kImportErrorDatabase)) == "database_failed");
    CHECK(std::string(importErrorName(kImportErrorMove)) == "move_failed");
    CHECK(std::string(importErrorName(kImportErrorProtected)) == "protected");
    CHECK(std::string(importErrorName(kImportErrorTooLarge)) == "too_large");
    CHECK(std::string(importErrorName(kImportErrorInvalidBook)) == "invalid_book");
    CHECK(std::string(importErrorName(kImportErrorUnpack)) == "unpack_failed");
    CHECK(std::string(importErrorName(kImportErrorNoSuchBook)) == "no_such_book");
    CHECK(std::string(importErrorName(kImportErrorNoOriginal)) == "no_original");
    CHECK(std::string(importErrorName(static_cast<ImportError>(99))) == "unknown");
}

TEST_CASE("a failed parse is reported with a user-facing import error")
{
    CHECK(importErrorForParse(kParseErrorDrm) == kImportErrorProtected);
    CHECK(importErrorForParse(kParseErrorPassword) == kImportErrorProtected);
    CHECK(importErrorForParse(kParseErrorTooLarge) == kImportErrorTooLarge);
    CHECK(importErrorForParse(kParseErrorInvalid) == kImportErrorInvalidBook);
    CHECK(importErrorForParse(kParseErrorNoContent) == kImportErrorInvalidBook);
    CHECK(importErrorForParse(kParseErrorUnpack) == kImportErrorUnpack);
    CHECK(importErrorForParse(kParseErrorThread) == kImportErrorUnpack);
    CHECK(importErrorForParse(kParseErrorCancelled) == kImportErrorUnpack);
    CHECK(importErrorForParse(kParseOk) == kImportErrorUnpack);
}

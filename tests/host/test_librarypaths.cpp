// Library folder and scan rules, identity and duplicate rules, limits.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/librarypaths.h"

using namespace berryreader::core;

namespace {
const std::string kInternal = "/accounts/1000/shared/documents";
const std::string kSd = "/accounts/1000/removable/sdcard";
}

TEST_CASE("path components: no empty, no dots, no separators")
{
    CHECK(isSafePathComponent("book.epub"));
    CHECK(isSafePathComponent("..a"));
    CHECK(isSafePathComponent("Sach tieng Viet.epub"));
    CHECK_FALSE(isSafePathComponent(""));
    CHECK_FALSE(isSafePathComponent("."));
    CHECK_FALSE(isSafePathComponent(".."));
    CHECK_FALSE(isSafePathComponent("a/b"));
    CHECK_FALSE(isSafePathComponent("a\\b"));
    CHECK_FALSE(isSafePathComponent(std::string("a\0b", 3)));
    CHECK_FALSE(isSafePathComponent(std::string(kMaxPathComponentBytes + 1, 'x')));
    CHECK(isSafePathComponent(std::string(kMaxPathComponentBytes, 'x')));
}

TEST_CASE("relative paths: ok, empty, parent, bad component, long, symlink")
{
    CHECK(checkRelativePath("a", false) == kPathOk);
    CHECK(checkRelativePath("a/b/c.epub", false) == kPathOk);
    CHECK(checkRelativePath("", false) == kPathEmpty);
    CHECK(checkRelativePath("a//b", false) == kPathEmpty);
    CHECK(checkRelativePath("/a", false) == kPathEmpty);
    CHECK(checkRelativePath("a/", false) == kPathEmpty);
    CHECK(checkRelativePath("a/../b", false) == kPathParent);
    CHECK(checkRelativePath("..", false) == kPathParent);
    CHECK(checkRelativePath("./a", false) == kPathParent);
    CHECK(checkRelativePath("a\\b", false) == kPathBadComponent);
    CHECK(checkRelativePath(std::string("a/b\0c", 5), false) == kPathBadComponent);
    CHECK(checkRelativePath(std::string(kMaxLibraryPathBytes + 1, 'x'), false) == kPathTooLong);
    CHECK(checkRelativePath("a/b", true) == kPathSymlink);
    CHECK(checkRelativePath("a/../b", true) == kPathParent);   // the path fault is reported first
}

TEST_CASE("volume of a path: internal, SD, other; component boundary and dot-dot")
{
    CHECK(volumeKindForPath(kInternal + "/Books", kInternal, kSd) == kVolumeInternal);
    CHECK(volumeKindForPath(kInternal, kInternal, kSd) == kVolumeInternal);
    CHECK(volumeKindForPath(kInternal + "/", kInternal, kSd) == kVolumeInternal);
    CHECK(volumeKindForPath(kSd + "/Books/x", kInternal, kSd) == kVolumeSd);
    CHECK(volumeKindForPath(kInternal + "-evil/Books", kInternal, kSd) == kVolumeOther);
    CHECK(volumeKindForPath(kInternal + "/../private", kInternal, kSd) == kVolumeOther);
    CHECK(volumeKindForPath("relative/path", kInternal, kSd) == kVolumeOther);
    CHECK(volumeKindForPath("", kInternal, kSd) == kVolumeOther);
    CHECK(volumeKindForPath("/etc", kInternal, kSd) == kVolumeOther);
    CHECK(volumeKindForPath(kInternal + "/x", "", "") == kVolumeOther);       // roots unknown
    CHECK(volumeKindForPath("/anything", "/", "") == kVolumeInternal);        // root as a volume
    CHECK(volumeKindForPath(kInternal + "/x", kInternal + "/", kSd) == kVolumeInternal);
}

TEST_CASE("an SD card mounted below the internal root is still the SD card")
{
    const std::string nested = kInternal + "/sdcard";
    CHECK(volumeKindForPath(nested + "/Books", kInternal, nested) == kVolumeSd);
    CHECK(volumeKindForPath(kInternal + "/Books", kInternal, nested) == kVolumeInternal);
}

TEST_CASE("sameVolume needs both paths on one known volume")
{
    CHECK(sameVolume(kInternal + "/a", kInternal + "/b", kInternal, kSd));
    CHECK(sameVolume(kSd + "/a", kSd + "/b", kInternal, kSd));
    CHECK_FALSE(sameVolume(kInternal + "/a", kSd + "/b", kInternal, kSd));
    CHECK_FALSE(sameVolume("/x", "/y", kInternal, kSd));
}

TEST_CASE("folder paths are normalised and overlap is detected")
{
    CHECK(normalizeFolderPath("/a/b/") == "/a/b");
    CHECK(normalizeFolderPath("/a/b///") == "/a/b");
    CHECK(normalizeFolderPath("/") == "/");
    CHECK(normalizeFolderPath("") == "");
    CHECK(foldersOverlap("/a/b", "/a/b/"));
    CHECK(foldersOverlap("/a/b", "/a/b/c"));      // one level inside
    CHECK(foldersOverlap("/a/b/c", "/a/b"));
    CHECK_FALSE(foldersOverlap("/a/b", "/a/b/c/d"));
    CHECK_FALSE(foldersOverlap("/a/b", "/a/c"));  // siblings
    CHECK(foldersOverlap("/a", "/b") == false);
    CHECK(foldersOverlap("/a", "/"));             // a is a direct child of the root
}

TEST_CASE("adding a folder: limits, bad paths, volumes, overlap")
{
    std::vector<std::string> existing;
    CHECK(checkAddFolder(existing, kInternal + "/Books", kInternal, kSd) == kAddFolderOk);
    CHECK(checkAddFolder(existing, kSd + "/Books/", kInternal, kSd) == kAddFolderOk);
    CHECK(checkAddFolder(existing, "", kInternal, kSd) == kAddFolderBadPath);
    CHECK(checkAddFolder(existing, "Books", kInternal, kSd) == kAddFolderBadPath);
    CHECK(checkAddFolder(existing, kInternal + "/a/../b", kInternal, kSd) == kAddFolderBadPath);
    CHECK(checkAddFolder(existing, kInternal + "//a", kInternal, kSd) == kAddFolderBadPath);
    CHECK(checkAddFolder(existing, kInternal + "/" + std::string(kMaxLibraryPathBytes, 'x'),
                         kInternal, kSd) == kAddFolderBadPath);
    CHECK(checkAddFolder(existing, "/etc/books", kInternal, kSd) == kAddFolderBadVolume);

    existing.push_back(kInternal + "/Books");
    CHECK(checkAddFolder(existing, kInternal + "/Books/", kInternal, kSd) == kAddFolderOverlaps);
    CHECK(checkAddFolder(existing, kInternal + "/Books/Fantasy", kInternal, kSd) == kAddFolderOverlaps);
    CHECK(checkAddFolder(existing, kInternal + "/Other", kInternal, kSd) == kAddFolderOk);
}

TEST_CASE("at most 16 folders")
{
    std::vector<std::string> existing;
    for (std::size_t i = 0; i < kMaxLibraryFolders; ++i) {
        existing.push_back(kInternal + "/f" + std::string(1, static_cast<char>('a' + i)));
    }
    CHECK(checkAddFolder(existing, kInternal + "/new", kInternal, kSd) == kAddFolderLimit);
    existing.pop_back();
    CHECK(checkAddFolder(existing, kInternal + "/new", kInternal, kSd) == kAddFolderOk);
}

TEST_CASE("scan: one level of subfolders, supported extensions only")
{
    CHECK(scanEntryAction(0, false, false, "a.epub") == kScanBook);
    CHECK(scanEntryAction(0, false, false, "a.TXT") == kScanBook);
    CHECK(scanEntryAction(0, false, false, "a.mobi") == kScanBook);
    CHECK(scanEntryAction(0, false, false, "a.prc") == kScanBook);
    CHECK(scanEntryAction(0, false, false, "a.azw3") == kScanBook);
    CHECK(scanEntryAction(1, false, false, "a.epub") == kScanBook);
    CHECK(scanEntryAction(0, false, false, "a.pdf") == kScanSkip);
    CHECK(scanEntryAction(0, false, false, "epub") == kScanSkip);
    CHECK(scanEntryAction(0, true, false, "Sub") == kScanDescend);
    CHECK(scanEntryAction(1, true, false, "Deeper") == kScanSkip);
    CHECK(scanEntryAction(2, false, false, "a.epub") == kScanSkip);
    CHECK(scanEntryAction(-1, false, false, "a.epub") == kScanSkip);
}

TEST_CASE("scan skips symlinks and unsafe names")
{
    CHECK(scanEntryAction(0, false, true, "a.epub") == kScanSkip);
    CHECK(scanEntryAction(0, true, true, "Sub") == kScanSkip);
    CHECK(scanEntryAction(0, true, false, "..") == kScanSkip);
    CHECK(scanEntryAction(0, true, false, ".") == kScanSkip);
    CHECK(scanEntryAction(0, false, false, "") == kScanSkip);
    CHECK(scanEntryAction(0, false, false, "a/b.epub") == kScanSkip);
}

TEST_CASE("an unchanged known file is not read; anything else is hashed")
{
    CHECK(classifyScannedFile(true, 100, 5000, 100, 5000) == kScanUnchanged);
    CHECK(classifyScannedFile(true, 100, 5000, 101, 5000) == kScanRehash);
    CHECK(classifyScannedFile(true, 100, 5000, 100, 5001) == kScanRehash);
    CHECK(classifyScannedFile(false, 0, 0, 0, 0) == kScanRehash);
    CHECK(classifyScannedFile(true, 0, 0, 0, 0) == kScanUnchanged);
}

TEST_CASE("hashed files: new book, duplicate source, relink")
{
    CHECK(classifyHashedFile(false, false, false) == kHashNewBook);
    CHECK(classifyHashedFile(false, true, true) == kHashNewBook);
    CHECK(classifyHashedFile(true, true, true) == kHashDuplicate);
    CHECK(classifyHashedFile(true, true, false) == kHashDuplicate);
    CHECK(classifyHashedFile(true, false, true) == kHashRelink);
    CHECK(classifyHashedFile(true, false, false) == kHashNewBook);   // no relink without the same size
}

TEST_CASE("the internal copy is the active source, the SD copy the fallback")
{
    std::vector<BookSource> present;
    CHECK(chooseActiveSource(present) == -1);
    present.push_back(BookSource(kSd + "/a.epub", kVolumeSd));
    CHECK(chooseActiveSource(present) == 0);
    present.push_back(BookSource(kInternal + "/a.epub", kVolumeInternal));
    present.push_back(BookSource(kInternal + "/b.epub", kVolumeInternal));
    CHECK(chooseActiveSource(present) == 1);          // the first internal copy
    std::vector<BookSource> twoSd;
    twoSd.push_back(BookSource("/x", kVolumeSd));
    twoSd.push_back(BookSource("/y", kVolumeOther));
    CHECK(chooseActiveSource(twoSd) == 0);
}

TEST_CASE("book limit: 5,000, reported not cut silently")
{
    BookLimitResult r = checkBookLimit(0, 10);
    CHECK(r.accepted == 10);
    CHECK_FALSE(r.exceeded);
    r = checkBookLimit(kMaxLibraryBooks - 3, 3);
    CHECK(r.accepted == 3);
    CHECK_FALSE(r.exceeded);
    r = checkBookLimit(kMaxLibraryBooks - 3, 5);
    CHECK(r.accepted == 3);
    CHECK(r.exceeded);
    r = checkBookLimit(kMaxLibraryBooks, 1);
    CHECK(r.accepted == 0);
    CHECK(r.exceeded);
    r = checkBookLimit(kMaxLibraryBooks + 10, 1);     // already over (e.g. an older limit)
    CHECK(r.accepted == 0);
    CHECK(r.exceeded);
    r = checkBookLimit(100, 0);
    CHECK(r.accepted == 0);
    CHECK_FALSE(r.exceeded);
}

// ---- More library path cases ----

TEST_CASE("volume kind names are the stored texts")
{
    CHECK(std::string(volumeKindName(kVolumeInternal)) == "internal");
    CHECK(std::string(volumeKindName(kVolumeSd)) == "sd");
    CHECK(std::string(volumeKindName(kVolumeOther)) == "other");
}

TEST_CASE("add a single book file in place: path, volume, extension")
{
    CHECK(checkAddFile(kInternal + "/Books/a.epub", kInternal, kSd) == kAddFileOk);
    CHECK(checkAddFile(kSd + "/a.TXT", kInternal, kSd) == kAddFileOk);
    CHECK(checkAddFile(kSd + "/a.azw3", kInternal, kSd) == kAddFileOk);
    CHECK(checkAddFile("", kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile("relative/a.epub", kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile(kInternal + "/x//a.epub", kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile(kInternal + "/../a.epub", kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile(kInternal + "/Books/", kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile(kInternal + "/" + std::string(kMaxLibraryPathBytes, 'x') + ".epub",
                       kInternal, kSd) == kAddFileBadPath);
    std::string withNul = kInternal + "/a";
    withNul.push_back(char(0));
    withNul += "b.epub";
    CHECK(checkAddFile(withNul, kInternal, kSd) == kAddFileBadPath);
    CHECK(checkAddFile("/etc/a.epub", kInternal, kSd) == kAddFileBadVolume);
    CHECK(checkAddFile(kInternal + "/a.pdf", kInternal, kSd) == kAddFileUnsupported);
    CHECK(checkAddFile(kInternal + "/epub", kInternal, kSd) == kAddFileUnsupported);
    // A name component over the limit is a bad path before the extension is looked at.
    CHECK(checkAddFile(kInternal + "/" + std::string(kMaxPathComponentBytes, 'x') + ".epub",
                       kInternal, kSd) == kAddFileBadPath);
}

TEST_CASE("scan relative path: name or subfolder/name, unsafe parts refused")
{
    CHECK(scanRelativePath("", "a.epub") == "a.epub");
    CHECK(scanRelativePath("Series", "a.epub") == "Series/a.epub");
    CHECK(scanRelativePath("", "").empty());
    CHECK(scanRelativePath("", "..").empty());
    CHECK(scanRelativePath("..", "a.epub").empty());
    CHECK(scanRelativePath("a/b", "a.epub").empty());
    CHECK(scanRelativePath("Series", "a/b.epub").empty());
}

TEST_CASE("a rehashed source: same content or replaced")
{
    const std::string a(64, 'a');
    const std::string upperA(64, 'A');
    const std::string b(64, 'b');
    CHECK(classifyRehashedSource(a, a) == kRehashSameContent);
    CHECK(classifyRehashedSource(a, upperA) == kRehashSameContent);
    CHECK(classifyRehashedSource(a, b) == kRehashReplaced);
    CHECK(classifyRehashedSource(a, "abc") == kRehashReplaced);
    CHECK(classifyRehashedSource("", "") == kRehashReplaced);   // no stored hash: never "same"
    CHECK(classifyRehashedSource(a, std::string(64, 'B')) == kRehashReplaced);
}

// ---- Non-ASCII paths: core works on bytes, UTF-8 stays as is ----

namespace {
/** "Sách tiên hiệp" as UTF-8 bytes (literals split so a hex escape never swallows the next letter). */
std::string vietnameseFolder()
{
    return std::string("S\xC3\xA1" "ch ti\xC3\xAA" "n hi\xE1\xBB\x87" "p");
}
/** "Đấu phá.epub" as UTF-8 bytes. */
std::string vietnameseBook()
{
    return std::string("\xC4\x90\xE1\xBA\xA5" "u ph\xC3\xA1" ".epub");
}
}

TEST_CASE("non-ASCII folder paths keep their UTF-8 bytes when normalised")
{
    const std::string folder = kInternal + "/" + vietnameseFolder();
    CHECK(normalizeFolderPath(folder) == folder);
    CHECK(normalizeFolderPath(folder + "///") == folder);
    CHECK(folder.size() > std::string("Sach tien hiep").size());   // multi-byte, not Latin-1 letters
}

TEST_CASE("non-ASCII scan relative paths round-trip byte for byte")
{
    CHECK(scanRelativePath("", vietnameseBook()) == vietnameseBook());
    CHECK(scanRelativePath(vietnameseFolder(), vietnameseBook()) == vietnameseFolder() + "/" + vietnameseBook());
    CHECK(checkRelativePath(vietnameseFolder() + "/" + vietnameseBook(), false) == kPathOk);
    CHECK(isSafePathComponent(vietnameseFolder()));
    CHECK(scanEntryAction(0, false, false, vietnameseBook()) == kScanBook);
    CHECK(scanEntryAction(0, true, false, vietnameseFolder()) == kScanDescend);
}

TEST_CASE("non-ASCII folders: overlap, volume and add rules work on UTF-8 bytes")
{
    const std::string folder = kInternal + "/" + vietnameseFolder();
    std::vector<std::string> existing;
    CHECK(checkAddFolder(existing, folder, kInternal, kSd) == kAddFolderOk);
    existing.push_back(folder);
    CHECK(checkAddFolder(existing, folder + "/", kInternal, kSd) == kAddFolderOverlaps);
    CHECK(checkAddFolder(existing, folder + "/" + vietnameseFolder(), kInternal, kSd) == kAddFolderOverlaps);
    CHECK(checkAddFolder(existing, kInternal + "/" + vietnameseFolder() + "2", kInternal, kSd) == kAddFolderOk);
    CHECK(foldersOverlap(folder, folder + "/"));
    CHECK_FALSE(foldersOverlap(folder, kInternal + "/Other"));
    CHECK(volumeKindForPath(folder, kInternal, kSd) == kVolumeInternal);
    CHECK(checkAddFile(folder + "/" + vietnameseBook(), kInternal, kSd) == kAddFileOk);
    // A name over the byte limit is judged in bytes, not characters.
    std::string longName;
    while (longName.size() <= kMaxPathComponentBytes) {
        longName += "\xC3\xA1";
    }
    CHECK_FALSE(isSafePathComponent(longName));
}

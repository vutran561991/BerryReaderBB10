// Policy of the untrusted BBIF folder validation.
#include "doctest.h"

#include <algorithm>
#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifvalidate.h"

using namespace berryreader::core;

namespace {

const char *kBook = "0123abcd-4567-89ab-cdef-0123456789ab";

BbifEntry file(const std::string &path, unsigned long long size = 10)
{
    BbifEntry e;
    e.path = path;
    e.size = size;
    return e;
}

BbifEntry dir(const std::string &path)
{
    BbifEntry e;
    e.path = path;
    e.isDirectory = true;
    return e;
}

/** Adds the five required files; returns the first error. */
BbifError addRequired(BbifFolderValidator *v)
{
    BbifError last = kBbifOk;
    last = v->addEntry(file(kBbifManifestName));
    last = v->addEntry(file(kBbifIndexName));
    last = v->addEntry(file(kBbifContentName, 1000));
    last = v->addEntry(file(kBbifStylesName));
    last = v->addEntry(file(kBbifTocName));
    return last;
}

std::string hex(char c)
{
    return std::string(64, c);
}

} // namespace

TEST_CASE("a complete generation folder validates")
{
    BbifFolderValidator v((BbifLimits()));
    CHECK(v.checkRoot(false) == kBbifOk);
    CHECK(addRequired(&v) == kBbifOk);
    CHECK(v.addEntry(dir("resources")) == kBbifOk);
    CHECK(v.addEntry(file("resources/cover.jpg", 500)) == kBbifOk);
    CHECK(v.finish() == kBbifOk);
    CHECK(v.error() == kBbifOk);
    CHECK(v.totalBytes() == 1540);   // four 10-byte files, content 1000, one resource 500
}

TEST_CASE("a folder without resources/ is fine; a missing required file is not")
{
    BbifFolderValidator ok((BbifLimits()));
    addRequired(&ok);
    CHECK(ok.finish() == kBbifOk);

    BbifFolderValidator missing((BbifLimits()));
    missing.addEntry(file(kBbifManifestName));
    missing.addEntry(file(kBbifIndexName));
    missing.addEntry(file(kBbifContentName));
    missing.addEntry(file(kBbifStylesName));
    CHECK(missing.finish() == kBbifMissingFile);        // toc.json absent
    CHECK(missing.error() == kBbifMissingFile);
    CHECK(BbifFolderValidator((BbifLimits())).finish() == kBbifMissingFile);
}

TEST_CASE("each of the five required files is needed")
{
    const char *names[5] = { kBbifManifestName, kBbifIndexName, kBbifContentName, kBbifStylesName,
                             kBbifTocName };
    for (int skip = 0; skip < 5; ++skip) {
        BbifFolderValidator v((BbifLimits()));
        for (int i = 0; i < 5; ++i) {
            if (i != skip) {
                v.addEntry(file(names[i]));
            }
        }
        CHECK(v.finish() == kBbifMissingFile);
    }
}

TEST_CASE("a symlink on the folder or on any entry refuses the generation")
{
    BbifFolderValidator root((BbifLimits()));
    CHECK(root.checkRoot(true) == kBbifSymlink);
    CHECK(addRequired(&root) == kBbifSymlink);          // stays refused
    CHECK(root.finish() == kBbifSymlink);

    BbifFolderValidator entry((BbifLimits()));
    BbifEntry link = file(kBbifManifestName);
    link.isSymlink = true;
    CHECK(entry.addEntry(link) == kBbifSymlink);

    BbifFolderValidator res((BbifLimits()));
    BbifEntry resLink = file("resources/a.png");
    resLink.isSymlink = true;
    CHECK(res.addEntry(resLink) == kBbifSymlink);
}

TEST_CASE("bad paths are refused: parent, empty component, absolute, backslash")
{
    const char *bad[] = { "../manifest.json", "resources/../manifest.json", "", "/manifest.json",
                          "resources//a", "resources\\a.png", "./manifest.json" };
    for (int i = 0; i < 7; ++i) {
        BbifFolderValidator v((BbifLimits()));
        CHECK(v.addEntry(file(bad[i])) == kBbifBadPath);
    }
}

TEST_CASE("unexpected names are refused")
{
    const char *odd[] = { "extra.txt", "Manifest.json", "manifest.json.bak", "resources",
                          "resources/", "resources/a/b.png", "other/file", "content.bin2" };
    for (int i = 0; i < 8; ++i) {
        BbifFolderValidator v((BbifLimits()));
        BbifEntry e = file(odd[i]);
        const BbifError error = v.addEntry(e);
        if (std::string(odd[i]) == "resources") {
            CHECK(error == kBbifWrongType);              // "resources" must be a directory
        } else if (std::string(odd[i]) == "resources/") {
            CHECK(error == kBbifBadPath);
        } else {
            CHECK((error == kBbifUnexpectedName));
        }
    }
}

TEST_CASE("types are checked: a directory named like a file, a file named resources")
{
    BbifFolderValidator d((BbifLimits()));
    CHECK(d.addEntry(dir(kBbifManifestName)) == kBbifWrongType);
    BbifFolderValidator f((BbifLimits()));
    CHECK(f.addEntry(file("resources")) == kBbifWrongType);
}

TEST_CASE("a subfolder inside resources/ is not expected")
{
    BbifFolderValidator v((BbifLimits()));
    CHECK(v.addEntry(dir("resources/sub")) == kBbifWrongType);
}

TEST_CASE("duplicates are refused")
{
    BbifFolderValidator a((BbifLimits()));
    CHECK(a.addEntry(file(kBbifTocName)) == kBbifOk);
    CHECK(a.addEntry(file(kBbifTocName)) == kBbifDuplicateEntry);
    BbifFolderValidator b((BbifLimits()));
    CHECK(b.addEntry(dir("resources")) == kBbifOk);
    CHECK(b.addEntry(dir("resources")) == kBbifDuplicateEntry);
}

TEST_CASE("per-file caps: at the cap passes, one over fails")
{
    BbifLimits limits;
    struct Case { const char *name; unsigned long long cap; };
    const Case cases[] = {
        { kBbifManifestName, limits.maxManifestBytes },
        { kBbifIndexName, limits.maxIndexBytes },
        { kBbifContentName, limits.maxContentBytes },
        { kBbifStylesName, limits.maxStylesBytes },
        { kBbifTocName, limits.maxTocBytes },
        { "resources/a.png", limits.maxResourceBytes }
    };
    for (int i = 0; i < 6; ++i) {
        limits.maxTotalBytes = static_cast<unsigned long long>(-1);
        BbifFolderValidator atCap(limits);
        CHECK(atCap.addEntry(file(cases[i].name, cases[i].cap)) == kBbifOk);
        BbifFolderValidator over(limits);
        CHECK(over.addEntry(file(cases[i].name, cases[i].cap + 1)) == kBbifFileTooLarge);
    }
}

TEST_CASE("default caps follow the existing format limits")
{
    const BbifLimits limits;
    CHECK(limits.maxIndexBytes == kBbifIndexHeaderBytes + kBbifIndexRecordBytes * kMaxBlocksPerBook);
    CHECK(limits.maxStylesBytes == kBbifStylesHeaderBytes + kBbifStyleRecordBytes * kMaxBbifStyles);
    CHECK(limits.maxResourceFiles == kMaxBbifResources);
    CHECK(limits.maxContentBytes < 4ULL * 1024 * 1024 * 1024);      // below the FAT file limit
}

TEST_CASE("the resource file count and the total size are capped")
{
    BbifLimits limits;
    limits.maxResourceFiles = 2;
    BbifFolderValidator many(limits);
    CHECK(many.addEntry(file("resources/a")) == kBbifOk);
    CHECK(many.addEntry(file("resources/b")) == kBbifOk);
    CHECK(many.addEntry(file("resources/c")) == kBbifTooManyFiles);

    BbifLimits tight;
    tight.maxTotalBytes = 100;
    BbifFolderValidator total(tight);
    CHECK(total.addEntry(file(kBbifManifestName, 60)) == kBbifOk);
    CHECK(total.addEntry(file(kBbifTocName, 41)) == kBbifTotalTooLarge);

    BbifFolderValidator exact(tight);
    CHECK(exact.addEntry(file(kBbifManifestName, 60)) == kBbifOk);
    CHECK(exact.addEntry(file(kBbifTocName, 40)) == kBbifOk);
    CHECK(exact.totalBytes() == 100);
}

TEST_CASE("the total check does not overflow with sizes near the 64-bit maximum")
{
    BbifLimits limits;
    limits.maxManifestBytes = static_cast<unsigned long long>(-1);
    limits.maxTocBytes = static_cast<unsigned long long>(-1);
    limits.maxTotalBytes = static_cast<unsigned long long>(-1);
    BbifFolderValidator v(limits);
    CHECK(v.addEntry(file(kBbifManifestName, static_cast<unsigned long long>(-1) - 5)) == kBbifOk);
    CHECK(v.addEntry(file(kBbifTocName, 10)) == kBbifTotalTooLarge);

    BbifLimits small;
    small.maxManifestBytes = static_cast<unsigned long long>(-1);
    BbifFolderValidator huge(small);
    CHECK(huge.addEntry(file(kBbifManifestName, static_cast<unsigned long long>(-1))) ==
          kBbifTotalTooLarge);
}

TEST_CASE("the first error sticks")
{
    BbifFolderValidator v((BbifLimits()));
    CHECK(v.addEntry(file("extra")) == kBbifUnexpectedName);
    CHECK(v.addEntry(file(kBbifManifestName)) == kBbifUnexpectedName);
    CHECK(v.error() == kBbifUnexpectedName);
}

TEST_CASE("classifyBbifPath names the expected files")
{
    CHECK(classifyBbifPath("manifest.json") == kBbifFileManifest);
    CHECK(classifyBbifPath("content.idx") == kBbifFileIndex);
    CHECK(classifyBbifPath("content.bin") == kBbifFileContent);
    CHECK(classifyBbifPath("styles.bin") == kBbifFileStyles);
    CHECK(classifyBbifPath("toc.json") == kBbifFileToc);
    CHECK(classifyBbifPath("resources/x.png") == kBbifFileResource);
    CHECK(classifyBbifPath("resources/") == kBbifFileUnknown);
    CHECK(classifyBbifPath("resources/../x") == kBbifFileUnknown);
    CHECK(classifyBbifPath("") == kBbifFileUnknown);
}

TEST_CASE("sha-256 text must be 64 hex digits")
{
    CHECK(isSha256Hex(std::string(64, 'a')));
    CHECK(isSha256Hex(std::string(64, 'F')));
    CHECK(isSha256Hex("0123456789abcdefABCDEF0123456789abcdefABCDEF0123456789abcdefABCD"));
    CHECK_FALSE(isSha256Hex(""));
    CHECK_FALSE(isSha256Hex(std::string(63, 'a')));
    CHECK_FALSE(isSha256Hex(std::string(65, 'a')));
    CHECK_FALSE(isSha256Hex(std::string(63, 'a') + "g"));
}

TEST_CASE("digest equality ignores case and refuses invalid text")
{
    CHECK(digestsEqual(hex('a'), hex('a')));
    CHECK(digestsEqual(hex('a'), hex('A')));
    CHECK_FALSE(digestsEqual(hex('a'), hex('b')));
    CHECK_FALSE(digestsEqual("", ""));                  // "no digest" never passes
    CHECK_FALSE(digestsEqual(hex('a'), "short"));
    CHECK_FALSE(digestsEqual(hex('a'), hex('a') + "0"));
    std::string oneOff = hex('a');
    oneOff[63] = 'b';
    CHECK_FALSE(digestsEqual(hex('a'), oneOff));
}

TEST_CASE("digest comparison names the first file that differs")
{
    BbifDigests stored;
    stored.manifest = hex('1'); stored.index = hex('2'); stored.styles = hex('3'); stored.toc = hex('4');
    BbifDigests computed = stored;
    std::string which;
    CHECK(compareDigests(stored, computed, &which) == kBbifOk);
    CHECK(compareDigests(stored, computed, 0) == kBbifOk);

    computed.styles = hex('9');
    CHECK(compareDigests(stored, computed, &which) == kBbifDigestMismatch);
    CHECK(which == "styles");
    computed.manifest = hex('9');
    CHECK(compareDigests(stored, computed, &which) == kBbifDigestMismatch);
    CHECK(which == "manifest");
    CHECK(compareDigests(stored, computed, 0) == kBbifDigestMismatch);

    computed = stored;
    computed.toc = hex('4');
    stored.index = "";                                  // never stored
    CHECK(compareDigests(stored, computed, &which) == kBbifDigestInvalid);
    CHECK(which == "index");
    CHECK(compareDigests(stored, computed, 0) == kBbifDigestInvalid);
    stored.index = hex('2');
    computed.toc = "zz";
    CHECK(compareDigests(stored, computed, &which) == kBbifDigestInvalid);
    CHECK(which == "toc");
}

TEST_CASE("generation locations need valid ids")
{
    CHECK(bbifGenerationRelativePath(kBook, "g-1_A") == std::string("BBIF/") + kBook + "/g-1_A");
    CHECK(bbifGenerationRelativePath("../etc", "g1").empty());
    CHECK(bbifGenerationRelativePath(kBook, "").empty());
    CHECK(bbifGenerationRelativePath(kBook, "../x").empty());
    CHECK(bbifGenerationRelativePath(kBook, "a/b").empty());
}

TEST_CASE("every error has a stable name")
{
    const BbifError all[] = { kBbifOk, kBbifBadLocation, kBbifBadPath, kBbifSymlink,
                              kBbifUnexpectedName, kBbifDuplicateEntry, kBbifWrongType,
                              kBbifFileTooLarge, kBbifTooManyFiles, kBbifTotalTooLarge,
                              kBbifMissingFile, kBbifDigestMismatch, kBbifDigestInvalid,
                              kBbifResourceMismatch, kBbifStructureInvalid, kBbifUnreadable };
    for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        CHECK(std::string(bbifErrorName(all[i])) != "unknown");
    }
    CHECK(std::string(bbifErrorName(static_cast<BbifError>(999))) == "unknown");
}

// ---- More validation cases ----

TEST_CASE("shared BBIF locations: root, staging root, book and staging folder")
{
    CHECK(bbifRootRelativePath() == "BBIF");
    CHECK(bbifStagingRootRelativePath() == "BBIF/.staging");
    CHECK(bbifBookRelativePath(kBook) == std::string("BBIF/") + kBook);
    CHECK(bbifStagingRelativePath(kBook) == std::string("BBIF/.staging/") + kBook);
    CHECK(bbifBookRelativePath("../x").empty());
    CHECK(bbifStagingRelativePath("").empty());
    // A book id can never be ".staging": the staging root and a book folder never collide.
    CHECK(bbifBookRelativePath(".staging").empty());
}

TEST_CASE("resources: found files must equal the manifest set")
{
    std::vector<std::string> manifest;
    manifest.push_back("resources/i0000.jpg");
    manifest.push_back("resources/i0001.png");
    std::vector<std::string> found = manifest;
    CHECK(compareResourceFiles(manifest, found) == kBbifOk);
    CHECK(compareResourceFiles(std::vector<std::string>(), std::vector<std::string>()) == kBbifOk);

    std::reverse(found.begin(), found.end());                  // order does not matter
    CHECK(compareResourceFiles(manifest, found) == kBbifOk);

    found.pop_back();                                          // a declared file is missing
    CHECK(compareResourceFiles(manifest, found) == kBbifResourceMismatch);
    found = manifest;
    found.push_back("resources/extra.png");                    // an undeclared file
    CHECK(compareResourceFiles(manifest, found) == kBbifResourceMismatch);
    found = manifest;
    found.push_back(found[0]);                                 // listed twice on disk
    CHECK(compareResourceFiles(manifest, found) == kBbifResourceMismatch);

    std::vector<std::string> twice = manifest;
    twice.push_back(twice[0]);                                 // declared twice
    CHECK(compareResourceFiles(twice, manifest) == kBbifResourceMismatch);

    std::vector<std::string> bad;
    bad.push_back("../evil.png");
    CHECK(compareResourceFiles(bad, bad) == kBbifBadPath);
    bad[0] = "resources/a/b.png";
    CHECK(compareResourceFiles(bad, bad) == kBbifBadPath);
    bad[0] = "content.bin";
    CHECK(compareResourceFiles(bad, bad) == kBbifBadPath);
}

TEST_CASE("resource header: mime, size and pixel cap")
{
    CHECK(checkResourceHeader("image/jpeg", 100, 50, "jpeg", 100, 50, 1000000) == kBbifOk);
    CHECK(checkResourceHeader("image/jpeg", 100, 50, "JPG", 100, 50, 1000000) == kBbifOk);
    CHECK(checkResourceHeader("image/png", 10, 10, "png", 10, 10, 1000000) == kBbifOk);
    CHECK(checkResourceHeader("IMAGE/GIF", 10, 10, "gif", 10, 10, 1000000) == kBbifOk);
    // swapped file: another codec, another size
    CHECK(checkResourceHeader("image/png", 10, 10, "jpeg", 10, 10, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", 10, 10, "png", 11, 10, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", 10, 10, "png", 10, 11, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/webp", 10, 10, "webp", 10, 10, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", 10, 10, "", 10, 10, 1000000) == kBbifResourceMismatch);
    // unreadable header (size 0 or negative) and the pixel cap
    CHECK(checkResourceHeader("image/png", 0, 0, "png", 0, 0, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", -1, 5, "png", -1, 5, 1000000) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", 1000, 1000, "png", 1000, 1000, 999999) == kBbifResourceMismatch);
    CHECK(checkResourceHeader("image/png", 1000, 1000, "png", 1000, 1000, 1000000) == kBbifOk);
    // 64-bit product: 100000 x 100000 does not wrap to a small number
    CHECK(checkResourceHeader("image/png", 100000, 100000, "png", 100000, 100000, 1000000) ==
          kBbifResourceMismatch);
}

#include "doctest.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <map>
#include <string>
#include <vector>

#include "core/ziparchive.h"
#include "core/zipextractor.h"
#include "core/zipfixture.h"

using namespace berryreader::core;

namespace {

/**
 * Writes a generated archive to a file in the test working folder (the archive reader
 * opens paths, like the app) and removes it at the end of the test.
 */
class FixtureFile
{
public:
    FixtureFile(const std::string &name, const std::string &bytes)
        : m_path("fixture-" + name + ".zip")
    {
        std::ofstream file(m_path.c_str(), std::ios::binary | std::ios::trunc);
        REQUIRE(file.good());
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }
    ~FixtureFile() { std::remove(m_path.c_str()); }
    const std::string &path() const { return m_path; }

private:
    std::string m_path;
};

/** Keeps small files in memory and only counts the bytes of large ones. */
class MemorySink : public ZipSink
{
public:
    MemorySink() : bytes(0), chunks(0), largestChunk(0), cancelAfterChunks(-1), failWrite(false),
                   failBegin(false), failEnd(false), failDirectory(false), m_open(false) {}

    bool createDirectory(const std::string &path)
    {
        directories.push_back(path);
        return !failDirectory;
    }
    bool beginFile(const std::string &path)
    {
        if (failBegin || files.count(path)) {
            return false;
        }
        m_current = path;
        files[path] = std::string();
        m_open = true;
        return true;
    }
    bool write(const char *data, std::size_t size)
    {
        ++chunks;
        bytes += size;
        if (size > largestChunk) {
            largestChunk = size;
        }
        if (files[m_current].size() < 4096) {
            files[m_current].append(data, size);
        }
        return !failWrite;
    }
    bool endFile()
    {
        m_open = false;
        return !failEnd;
    }
    bool cancelled() const { return cancelAfterChunks >= 0 && chunks >= cancelAfterChunks; }

    std::map<std::string, std::string> files;
    std::vector<std::string> directories;
    unsigned long long bytes;
    long chunks;
    std::size_t largestChunk;
    long cancelAfterChunks;
    bool failWrite;
    bool failBegin;
    bool failEnd;
    bool failDirectory;

private:
    std::string m_current;
    bool m_open;
};

ZipExtractResult extract(const std::string &name, const std::string &bytes, MemorySink *sink,
                         bool epub = true, const ZipLimits &limits = ZipLimits())
{
    FixtureFile file(name, bytes);
    ZipArchive archive;
    REQUIRE(archive.open(file.path()));
    const ZipExtractResult result = extractZip(archive, limits, epub, sink);
    archive.close();
    return result;
}

} // namespace

TEST_CASE("EPUB 2 sample extracts every file with its content")
{
    MemorySink sink;
    const ZipExtractResult result = extract("epub2", epub2Fixture(), &sink);
    CHECK(result.error == kZipOk);
    CHECK(result.files == 6);
    CHECK(result.directories == 0);
    CHECK(result.encryption == kEncryptionNone);
    CHECK(result.entry.empty());
    CHECK(sink.files["mimetype"] == "application/epub+zip");
    CHECK(sink.files["META-INF/container.xml"].find("OEBPS/content.opf") != std::string::npos);
    CHECK(sink.files["OEBPS/content.opf"].find("version=\"2.0\"") != std::string::npos);
    CHECK(sink.files.count("OEBPS/toc.ncx") == 1);
    CHECK(sink.files.count("OEBPS/chapter1.xhtml") == 1);
    CHECK(sink.files.count("OEBPS/style.css") == 1);
    CHECK(result.bytes == sink.bytes);
}

TEST_CASE("EPUB 3 sample extracts with its folder entry and UTF-8 text")
{
    MemorySink sink;
    const ZipExtractResult result = extract("epub3", epub3Fixture(), &sink);
    CHECK(result.error == kZipOk);
    CHECK(result.files == 6);
    CHECK(result.directories == 1);
    REQUIRE(sink.directories.size() == 1);
    CHECK(sink.directories[0] == "META-INF");
    CHECK(sink.files["EPUB/package.opf"].find("version=\"3.0\"") != std::string::npos);
    CHECK(sink.files["EPUB/text/ch1.xhtml"].find("ti\xe1\xba\xbfng Vi\xe1\xbb\x87t") !=
          std::string::npos);
}

TEST_CASE("font obfuscation is accepted, DRM is refused before anything is written")
{
    MemorySink fonts;
    const ZipExtractResult accepted = extract("fonts", fontObfuscatedEpubFixture(), &fonts);
    CHECK(accepted.error == kZipOk);
    CHECK(accepted.encryption == kEncryptionFontsOnly);
    CHECK(fonts.files.count("EPUB/fonts/a.otf") == 1);

    MemorySink drm;
    const ZipExtractResult refused = extract("drm", drmEpubFixture(), &drm);
    CHECK(refused.error == kZipErrorDrm);
    CHECK(refused.encryption == kEncryptionDrm);
    CHECK(refused.entry == "META-INF/encryption.xml");
    CHECK(drm.files.empty());

    // Without the EPUB check the same archive is a plain ZIP.
    MemorySink plain;
    CHECK(extract("drm-plain", drmEpubFixture(), &plain, false).error == kZipOk);
}

TEST_CASE("zip-slip and absolute paths are refused before anything is written")
{
    MemorySink slip;
    const ZipExtractResult up = extract("slip", zipSlipFixture(), &slip);
    CHECK(up.error == kZipErrorUnsafePath);
    CHECK(up.entry == "../evil.txt");
    CHECK(slip.files.empty());

    MemorySink absolute;
    const ZipExtractResult root = extract("absolute", absolutePathFixture(), &absolute);
    CHECK(root.error == kZipErrorUnsafePath);
    CHECK(root.entry == "/tmp/evil.txt");
    CHECK(absolute.files.empty());

    std::vector<ZipFixtureEntry> entries;
    entries.push_back(ZipFixtureEntry("a.txt", "a"));
    entries.push_back(ZipFixtureEntry("..\\evil.txt", "b"));
    MemorySink backslash;
    CHECK(extract("backslash", buildZipFixture(entries), &backslash).error == kZipErrorUnsafePath);
    entries[1].name = "C:/evil.txt";
    MemorySink drive;
    CHECK(extract("drive", buildZipFixture(entries), &drive).error == kZipErrorUnsafePath);
}

TEST_CASE("zip bomb, huge entry and lying header are refused")
{
    MemorySink bomb;
    const ZipExtractResult ratio = extract("bomb", zipBombFixture(), &bomb);
    CHECK(ratio.error == kZipErrorRatio);
    CHECK(bomb.files.empty());

    MemorySink huge;
    CHECK(extract("huge", hugeEntryFixture(), &huge).error == kZipErrorEntryTooLarge);
    CHECK(huge.files.empty());

    // The header claims 1,000 bytes; the stream holds 21 MB. Never more than the declared
    // size is produced, and the CRC check refuses the entry.
    MemorySink liar;
    const ZipExtractResult lie = extract("liar", lyingHeaderFixture(), &liar);
    CHECK(lie.error == kZipErrorCorrupt);
    CHECK(liar.bytes <= 1000);
    CHECK(lie.entry == "small.txt");
}

TEST_CASE("actual bytes are metered while streaming, in bounded chunks")
{
    // A 3 MB entry is written in chunks of at most kZipChunkBytes, and the byte count is
    // the bytes actually produced.
    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry big("big.bin", "");
    big.zeroBytes = 3UL * 1024 * 1024;
    entries.push_back(big);
    ZipLimits limits;
    limits.maxRatio = 0;  // zeros compress far beyond 100:1; only sizes are tested here
    MemorySink sink;
    const ZipExtractResult result = extract("big", buildZipFixture(entries), &sink, false, limits);
    CHECK(result.error == kZipOk);
    CHECK(result.bytes == 3ULL * 1024 * 1024);
    CHECK(sink.largestChunk <= static_cast<std::size_t>(kZipChunkBytes));
    CHECK(sink.chunks >= 48);
}

TEST_CASE("symlinks, encrypted entries and duplicates are refused")
{
    std::vector<ZipFixtureEntry> link;
    link.push_back(ZipFixtureEntry("a.txt", "a"));
    link.push_back(ZipFixtureEntry("link", "/etc/passwd"));
    link[1].externalAttributes = zipSymlinkAttributes();
    MemorySink sinkLink;
    CHECK(extract("link", buildZipFixture(link), &sinkLink).error == kZipErrorSpecialFile);

    std::vector<ZipFixtureEntry> locked;
    locked.push_back(ZipFixtureEntry("a.txt", "a"));
    locked[0].flags = 1;
    MemorySink sinkLocked;
    CHECK(extract("locked", buildZipFixture(locked), &sinkLocked).error == kZipErrorEncrypted);

    std::vector<ZipFixtureEntry> twice;
    twice.push_back(ZipFixtureEntry("OEBPS/a.xhtml", "a"));
    twice.push_back(ZipFixtureEntry("OEBPS/A.XHTML", "b"));
    MemorySink sinkTwice;
    CHECK(extract("twice", buildZipFixture(twice), &sinkTwice).error == kZipErrorDuplicate);
    CHECK(sinkTwice.files.empty());
}

TEST_CASE("a corrupt entry after a good one fails mid-way")
{
    MemorySink sink;
    const ZipExtractResult result = extract("corrupt", corruptSecondEntryFixture(), &sink);
    CHECK(result.error == kZipErrorCorrupt);
    CHECK(result.entry == "OEBPS/second.xhtml");
    CHECK(result.files == 1);
    // The caller removes the partial output; the sink saw the first file.
    CHECK(sink.files.count("OEBPS/first.xhtml") == 1);
}

TEST_CASE("cancel and write failures stop the extraction")
{
    MemorySink cancelled;
    cancelled.cancelAfterChunks = 0;
    CHECK(extract("cancel-start", epub2Fixture(), &cancelled).error == kZipErrorCancelled);

    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry big("big.bin", "");
    big.zeroBytes = 1024 * 1024;
    entries.push_back(big);
    ZipLimits limits;
    limits.maxRatio = 0;
    MemorySink midway;
    midway.cancelAfterChunks = 2;
    const ZipExtractResult stopped =
        extract("cancel-mid", buildZipFixture(entries), &midway, false, limits);
    CHECK(stopped.error == kZipErrorCancelled);
    CHECK(midway.chunks == 2);

    MemorySink write;
    write.failWrite = true;
    CHECK(extract("fail-write", epub2Fixture(), &write).error == kZipErrorWrite);
    MemorySink begin;
    begin.failBegin = true;
    CHECK(extract("fail-begin", epub2Fixture(), &begin).error == kZipErrorWrite);
    MemorySink end;
    end.failEnd = true;
    CHECK(extract("fail-end", epub2Fixture(), &end).error == kZipErrorWrite);
    MemorySink folder;
    folder.failDirectory = true;
    CHECK(extract("fail-dir", epub3Fixture(), &folder).error == kZipErrorWrite);
}

TEST_CASE("too many entries are refused from the stated count")
{
    std::vector<ZipFixtureEntry> entries;
    for (int i = 0; i < 5001; ++i) {
        std::ostringstream name;
        name << "f" << i;
        ZipFixtureEntry entry(name.str(), "");
        entry.deflate = false;
        entries.push_back(entry);
    }
    MemorySink sink;
    CHECK(extract("many", buildZipFixture(entries), &sink).error == kZipErrorTooManyEntries);
    CHECK(sink.files.empty());
}

TEST_CASE("the archive reader handles missing files, non-ZIP data and empty archives")
{
    ZipArchive archive;
    CHECK_FALSE(archive.isOpen());
    CHECK(archive.first() == ZipArchive::kStepError);
    CHECK(archive.next() == ZipArchive::kStepError);
    CHECK_FALSE(archive.locate("mimetype"));
    ZipEntryHeader header;
    CHECK_FALSE(archive.header(&header));
    CHECK_FALSE(archive.openEntry());
    char buffer[16];
    CHECK(archive.read(buffer, sizeof(buffer)) == -1);
    CHECK(archive.closeEntry());
    CHECK_FALSE(archive.open("fixture-does-not-exist.zip"));

    {
        FixtureFile junk("junk", std::string(1000, 'J'));
        CHECK_FALSE(archive.open(junk.path()));
    }
    {
        // minizip 1.2.8 cannot open an end record at offset 0, which is what a bare
        // empty archive is; four leading bytes (like a self-extractor stub) make it valid.
        FixtureFile bare("bare", buildZipFixture(std::vector<ZipFixtureEntry>()));
        CHECK_FALSE(archive.open(bare.path()));
        FixtureFile empty("empty", "STUB" + buildZipFixture(std::vector<ZipFixtureEntry>()));
        REQUIRE(archive.open(empty.path()));
        CHECK(archive.declaredEntries() == 0);
        CHECK(archive.first() == ZipArchive::kStepEnd);
        MemorySink sink;
        const ZipExtractResult result = extractZip(archive, ZipLimits(), true, &sink);
        CHECK(result.error == kZipOk);
        CHECK(result.files == 0);
        archive.close();
        archive.close();
    }
    MemorySink none;
    CHECK(extractZip(archive, ZipLimits(), true, &none).error == kZipErrorOpen);
}

TEST_CASE("the archive reader reads one entry by name and in chunks")
{
    FixtureFile file("read", epub2Fixture());
    ZipArchive archive;
    REQUIRE(archive.open(file.path()));
    CHECK(archive.declaredEntries() == 6);
    CHECK_FALSE(archive.locate("MIMETYPE"));
    REQUIRE(archive.locate("mimetype"));
    ZipEntryHeader header;
    REQUIRE(archive.header(&header));
    CHECK(header.name == "mimetype");
    CHECK(header.method == 0);
    CHECK(header.uncompressedSize == 20);
    REQUIRE(archive.openEntry());
    char buffer[8];
    std::string text;
    long count;
    while ((count = archive.read(buffer, sizeof(buffer))) > 0) {
        text.append(buffer, static_cast<std::size_t>(count));
    }
    CHECK(count == 0);
    CHECK(text == "application/epub+zip");
    CHECK(archive.closeEntry());
    // Reopening the archive while an entry is open closes the entry first.
    REQUIRE(archive.locate("OEBPS/style.css"));
    REQUIRE(archive.openEntry());
    REQUIRE(archive.open(file.path()));
    CHECK(archive.first() == ZipArchive::kStepEntry);
    REQUIRE(archive.openEntry());
    archive.close();
}

TEST_CASE("encryption.xml check reads the entry from the archive")
{
    FixtureFile fonts("enc-fonts", fontObfuscatedEpubFixture());
    ZipArchive archive;
    REQUIRE(archive.open(fonts.path()));
    CHECK(checkEpubEncryption(archive, ZipLimits()) == kEncryptionFontsOnly);
    archive.close();

    FixtureFile plain("enc-none", epub3Fixture());
    REQUIRE(archive.open(plain.path()));
    CHECK(checkEpubEncryption(archive, ZipLimits()) == kEncryptionNone);
    archive.close();

    // A broken encryption.xml entry (bad CRC) is not trusted.
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(ZipFixtureEntry("META-INF/encryption.xml", "<encryption/>"));
    entries[0].corruptCrc = true;
    FixtureFile broken("enc-broken", buildZipFixture(entries));
    REQUIRE(archive.open(broken.path()));
    CHECK(checkEpubEncryption(archive, ZipLimits()) == kEncryptionMalformed);
    archive.close();
    MemorySink sink;
    CHECK(extract("enc-broken-extract", buildZipFixture(entries), &sink).error == kZipErrorDrm);
}

#include "doctest.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <string>

#include "core/mobifixture.h"
#include "core/mobiunpack.h"
#include "core/palmdb.h"

using namespace berryreader::core;

namespace {

const char *const kImage = "\xFF\xD8\xFF\xE0 not a real JPEG";

/** Writes a generated book to a file in the test working folder; removed at the end of the test. */
class FixtureFile
{
public:
    FixtureFile(const std::string &name, const std::string &bytes) : m_path("fixture-" + name + ".mobi")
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

/** Keeps the files in memory; can refuse a write or ask to stop after a number of files. */
class MemorySink : public MobiSink
{
public:
    MemorySink() : failOn(), stopAfter(-1), stopAfterChecks(-1), checks(0) {}

    bool writeFile(const std::string &name, const unsigned char *data, std::size_t size)
    {
        if (name == failOn) {
            return false;
        }
        files[name] = std::string(reinterpret_cast<const char *>(data), size);
        return true;
    }
    bool cancelled() const
    {
        ++checks;
        return (stopAfter >= 0 && static_cast<int>(files.size()) >= stopAfter) ||
               (stopAfterChecks >= 0 && checks > stopAfterChecks);
    }

    const std::string &file(const std::string &name) { return files[name]; }
    bool has(const std::string &name) const { return files.count(name) != 0; }

    std::map<std::string, std::string> files;
    std::string failOn;
    int stopAfter;         ///< Cancel once this many files were written (-1: never).
    int stopAfterChecks;   ///< Cancel after this many calls of cancelled() (-1: never).
    mutable int checks;
};

MobiUnpackResult unpack(const std::string &name, const std::string &bytes, MemorySink *sink)
{
    const FixtureFile file(name, bytes);
    return unpackMobi(file.path(), sink);
}

bool contains(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("mobi: a MOBI 6 book unpacks like an EPUB: OPF with EXTH metadata, HTML, cover image")
{
    MemorySink sink;
    const MobiUnpackResult result = unpack("mobi6", mobi6Fixture(kImage), &sink);
    REQUIRE_MESSAGE(result.error == kParseOk, result.detail);
    CHECK(result.flavour == kMobiFlavourMobi6);
    CHECK_FALSE(result.hybrid);
    CHECK(result.databaseName == "Fixture_MOBI6");
    REQUIRE(sink.has(result.packageFile));
    CHECK(result.packageFile.substr(result.packageFile.size() - 4) == ".opf");
    CHECK(result.files == sink.files.size());

    const std::string opf = sink.file(result.packageFile);
    CHECK(contains(opf, kMobiFixtureTitle));
    CHECK(contains(opf, kMobiFixtureAuthor));
    CHECK(contains(opf, kMobiFixtureIsbn));
    CHECK(contains(opf, "<dc:language>vi</dc:language>"));
    CHECK(contains(opf, "name=\"cover\" content=\"resource00000\""));
    CHECK(contains(opf, "href=\"part00000.html\""));

    REQUIRE(sink.has("part00000.html"));
    const std::string html = sink.file("part00000.html");
    CHECK(contains(html, kMobiFixtureText));
    CHECK(contains(html, "resource00000.jpg"));
    // The `filepos` link became a fragment link with a matching anchor.
    CHECK(contains(html, "<a href=\"#0000000"));
    CHECK(contains(html, "<a id=\"0000000"));
    CHECK(sink.file("resource00000.jpg") == kImage);
    // libmobi does not sanitise: the hostile markup is still there for the sanitiser to remove.
    CHECK(contains(html, "<script>"));
}

TEST_CASE("mobi: a KF8 (AZW3) book gives its stylesheet flow and resolved kindle: links")
{
    MemorySink sink;
    const MobiUnpackResult result = unpack("kf8", kf8Fixture(kImage), &sink);
    REQUIRE_MESSAGE(result.error == kParseOk, result.detail);
    CHECK(result.flavour == kMobiFlavourKf8);
    REQUIRE(sink.has("part00000.html"));
    REQUIRE(sink.has("flow00001.css"));
    const std::string html = sink.file("part00000.html");
    CHECK(contains(html, kMobiFixtureText));
    CHECK(contains(html, "flow00001.css"));
    CHECK(contains(html, "resource00000.jpg"));
    CHECK_FALSE(contains(html, "kindle:"));
    CHECK(contains(sink.file("flow00001.css"), "text-indent"));
    CHECK_FALSE(sink.has("flow00002.css"));   // the flow nothing links is not unpacked
    CHECK(result.skipped >= 1);
    const std::string opf = sink.file(result.packageFile);
    CHECK(contains(opf, kMobiFixtureTitle));
    CHECK(contains(opf, "name=\"cover\" content=\"resource00000\""));
}

TEST_CASE("mobi: a PalmDOC book gives its text and the database name")
{
    MemorySink sink;
    const std::string text = std::string(5000, 'a') + "\nsecond line\n";
    const MobiUnpackResult result = unpack("palmdoc", palmDocFixture("Old Book", text), &sink);
    REQUIRE_MESSAGE(result.error == kParseOk, result.detail);
    CHECK(result.flavour == kMobiFlavourPalmDoc);
    CHECK(result.databaseName == "Old Book");
    CHECK(result.textFile == "text.txt");
    CHECK(result.packageFile.empty());
    CHECK(sink.file("text.txt") == text);
    CHECK(result.files == 1);
    CHECK(result.bytes == static_cast<long long>(text.size()));
}

TEST_CASE("mobi: DRM is refused, from the header flag")
{
    MemorySink sink;
    const MobiUnpackResult result = unpack("drm", mobi6Fixture(kImage, true), &sink);
    CHECK(result.error == kParseErrorDrm);
    CHECK(sink.files.empty());
}

TEST_CASE("mobi: non-book, damaged and oversized files are refused before anything is written")
{
    struct Case { const char *name; std::string bytes; ParseError error; const char *detail; };
    const Case cases[] = {
        { "nonbook", nonBookPalmFixture(), kParseErrorInvalid, "not a book" },
        { "truncated", truncatedHeaderFixture(), kParseErrorInvalid, "header" },
        { "empty", std::string(), kParseErrorInvalid, "header" },
        { "hugecount", hugeRecordCountFixture(), kParseErrorInvalid, "record list" },
        { "backwards", backwardOffsetsFixture(), kParseErrorInvalid, "offset" },
        { "hugetext", hugeTextFixture(), kParseErrorTooLarge, "limit" },
        { "replica", palmDocFixture("Replica", "%MOP fake print replica"), kParseErrorInvalid, "Replica" },
        { "random", std::string(4096, '\x5A'), kParseErrorInvalid, "not a book" },
        { "oversized", oversizedTextRecordsFixture(), kParseErrorTooLarge, "limit" },
    };
    for (std::size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        CAPTURE(cases[i].name);
        MemorySink sink;
        const MobiUnpackResult result = unpack(cases[i].name, cases[i].bytes, &sink);
        CHECK(result.error == cases[i].error);
        CHECK(contains(result.detail, cases[i].detail));
        CHECK(sink.files.empty());
    }
}

TEST_CASE("mobi: a broken EXTH header is ignored, the book still opens without its metadata")
{
    MemorySink sink;
    MobiUnpackResult result = unpack("badexth", badExthLengthFixture(kImage), &sink);
    REQUIRE_MESSAGE(result.error == kParseOk, result.detail);
    std::string opf = sink.file(result.packageFile);
    CHECK_FALSE(contains(opf, kMobiFixtureIsbn));
    CHECK(contains(opf, kMobiFixtureTitle));   // the full name in record 0 is still read
    CHECK(sink.has("part00000.html"));

    MemorySink second;
    result = unpack("badexthrecord", badExthRecordFixture(kImage), &second);
    REQUIRE_MESSAGE(result.error == kParseOk, result.detail);
    opf = second.file(result.packageFile);
    CHECK_FALSE(contains(opf, kMobiFixtureIsbn));
}

TEST_CASE("mobi: libmobi load and parse failures are reported with the libmobi status")
{
    MemorySink sink;
    MobiUnpackResult result = unpack("hybrid", brokenHybridFixture(kImage), &sink);
    CHECK(result.error == kParseErrorInvalid);
    CHECK(contains(result.detail, "load: libmobi error "));
    CHECK(sink.files.empty());

    MemorySink second;
    result = unpack("fdst", corruptFdstFixture(kImage), &second);
    CHECK(result.error == kParseErrorInvalid);
    CHECK(contains(result.detail, "parse: libmobi error 3"));   // MOBI_DATA_CORRUPT
    CHECK(second.files.empty());
}

TEST_CASE("mobi: libmobi statuses map to stable parse errors")
{
    CHECK(parseErrorForMobi(0) == kParseOk);                     // MOBI_SUCCESS
    CHECK(parseErrorForMobi(5) == kParseErrorDrm);               // MOBI_FILE_ENCRYPTED
    CHECK(parseErrorForMobi(11) == kParseErrorDrm);              // MOBI_DRM_PIDINV
    CHECK(parseErrorForMobi(12) == kParseErrorDrm);              // MOBI_DRM_KEYNOTFOUND
    CHECK(parseErrorForMobi(13) == kParseErrorDrm);              // MOBI_DRM_UNSUPPORTED
    CHECK(parseErrorForMobi(15) == kParseErrorDrm);              // MOBI_DRM_EXPIRED
    CHECK(parseErrorForMobi(7) == kParseErrorTooLarge);          // MOBI_MALLOC_FAILED
    CHECK(parseErrorForMobi(3) == kParseErrorInvalid);           // MOBI_DATA_CORRUPT
    CHECK(parseErrorForMobi(6) == kParseErrorInvalid);           // MOBI_FILE_UNSUPPORTED
    CHECK(parseErrorForMobi(1) == kParseErrorInvalid);           // MOBI_ERROR
}

TEST_CASE("mobi: a missing file, a sink failure and a cancel are reported")
{
    MemorySink sink;
    CHECK(unpackMobi("no-such-book.mobi", &sink).error == kParseErrorInvalid);

    MemorySink failing;
    failing.failOn = "part00000.html";
    MobiUnpackResult result = unpack("sinkfail", mobi6Fixture(kImage), &failing);
    CHECK(result.error == kParseErrorUnpack);
    CHECK(contains(result.detail, "part00000.html"));

    MemorySink failingText;
    failingText.failOn = "text.txt";
    result = unpack("sinkfailtext", palmDocFixture("T", "text"), &failingText);
    CHECK(result.error == kParseErrorUnpack);
    CHECK(result.textFile.empty());

    MemorySink stopped;
    stopped.stopAfter = 0;
    CHECK(unpack("cancel0", mobi6Fixture(kImage), &stopped).error == kParseErrorCancelled);

    MemorySink failingCss;
    failingCss.failOn = "flow00001.css";
    result = unpack("sinkfailcss", kf8Fixture(kImage), &failingCss);
    CHECK(result.error == kParseErrorUnpack);

    // The cancel checked after libmobi loaded the file, before it decodes anything.
    MemorySink stoppedAfterLoad;
    stoppedAfterLoad.stopAfterChecks = 1;
    CHECK(unpack("cancelload", mobi6Fixture(kImage), &stoppedAfterLoad).error == kParseErrorCancelled);
    CHECK(stoppedAfterLoad.files.empty());

    MemorySink stoppedLater;
    stoppedLater.stopAfter = 1;
    result = unpack("cancel1", mobi6Fixture(kImage), &stoppedLater);
    CHECK(result.error == kParseErrorCancelled);
    CHECK(stoppedLater.files.size() == 1);
}

TEST_CASE("mobi: no more than kMaxMobiFiles files are written")
{
    MemorySink sink;
    const MobiUnpackResult result = unpack("many", manyImagesFixture(kMaxMobiFiles + 5), &sink);
    CHECK(result.error == kParseErrorTooLarge);
    CHECK(sink.files.size() == kMaxMobiFiles);
}

TEST_CASE("mobi: flavour names are stable")
{
    CHECK(std::string(mobiFlavourName(kMobiFlavourMobi6)) == "mobi6");
    CHECK(std::string(mobiFlavourName(kMobiFlavourKf8)) == "kf8");
    CHECK(std::string(mobiFlavourName(kMobiFlavourPalmDoc)) == "palmdoc");
    CHECK(std::string(mobiFlavourName(static_cast<MobiFlavour>(99))) == "unknown");
}

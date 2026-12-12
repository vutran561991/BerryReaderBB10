#include "doctest.h"

#include <string>
#include <vector>

#include "core/mobifixture.h"
#include "core/palmdb.h"

using namespace berryreader::core;

namespace {

const unsigned char *bytes(const std::string &text)
{
    return reinterpret_cast<const unsigned char *>(text.data());
}

ParseError check(const std::string &file, PalmDatabase *db = 0, std::string *detail = 0)
{
    return checkPalmDatabase(bytes(file), file.size(), static_cast<long long>(file.size()), db, detail);
}

unsigned long offsetOfRecord0(const std::string &file)
{
    PalmDatabase db;
    REQUIRE(check(file, &db) == kParseOk);
    return db.record0Offset;
}

} // namespace

TEST_CASE("palmdb: a MOBI book and a PalmDOC book are recognised")
{
    PalmDatabase db;
    const std::string mobi = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    REQUIRE(check(mobi, &db) == kParseOk);
    CHECK(db.kind == kPalmMobiBook);
    CHECK(db.name == "Fixture_MOBI6");
    CHECK(db.type == "BOOK");
    CHECK(db.creator == "MOBI");
    CHECK(db.recordCount == 3);
    CHECK(db.record0Offset == 78 + 3 * 8 + 2);
    CHECK(db.record0Size > kRecord0HeaderBytes);
    CHECK(checkRecord0(bytes(mobi) + db.record0Offset, kRecord0HeaderBytes, db, 0) == kParseOk);

    const std::string doc = palmDocFixture("Old text", "Hello");
    REQUIRE(check(doc, &db) == kParseOk);
    CHECK(db.kind == kPalmTextRead);
    CHECK(db.name == "Old text");
    CHECK(db.recordCount == 2);
}

TEST_CASE("palmdb: a single record runs to the end of the file")
{
    std::vector<std::string> records(1, std::string(40, 'x'));
    const std::string file = buildPalmDatabase("One", "TEXt", "REAd", records);
    PalmDatabase db;
    REQUIRE(check(file, &db) == kParseOk);
    CHECK(db.record0Size == 40);
}

TEST_CASE("palmdb: the size limit is checked first")
{
    const std::string mobi = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    std::string detail;
    CHECK(checkPalmDatabase(bytes(mobi), mobi.size(), kMaxMobiFileBytes + 1, 0, &detail) ==
          kParseErrorTooLarge);
    CHECK(detail.find("limit") != std::string::npos);
    CHECK(checkPalmDatabase(bytes(mobi), mobi.size(), kMaxMobiFileBytes, 0, 0) == kParseOk);  // at the limit
}

TEST_CASE("palmdb: hostile headers are refused before libmobi")
{
    std::string detail;
    CHECK(check(truncatedHeaderFixture(), 0, &detail) == kParseErrorInvalid);
    CHECK(detail.find("header") != std::string::npos);
    CHECK(check(std::string(), 0, 0) == kParseErrorInvalid);
    CHECK(checkPalmDatabase(0, 0, 100, 0, 0) == kParseErrorInvalid);

    CHECK(check(hugeRecordCountFixture(), 0, &detail) == kParseErrorInvalid);
    CHECK(detail.find("record list") != std::string::npos);

    CHECK(check(backwardOffsetsFixture(), 0, &detail) == kParseErrorInvalid);
    CHECK(detail.find("offset") != std::string::npos);

    // An offset past the end of the file.
    std::string past = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    past[78 + 2 * 8] = '\x7F';
    CHECK(check(past, 0, &detail) == kParseErrorInvalid);

    // An offset that points into the record list itself.
    std::string inside = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    inside[78] = 0;
    inside[79] = 0;
    inside[80] = 0;
    inside[81] = 10;
    CHECK(check(inside, 0, &detail) == kParseErrorInvalid);

    // The list was not read whole by the caller.
    const std::string mobi = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    CHECK(checkPalmDatabase(bytes(mobi), 80, static_cast<long long>(mobi.size()), 0, &detail) ==
          kParseErrorInvalid);
    CHECK(detail.find("not read whole") != std::string::npos);
}

TEST_CASE("palmdb: a database without records, or one that is not a book, is refused")
{
    std::string detail;
    CHECK(check(buildPalmDatabase("Empty", "BOOK", "MOBI", std::vector<std::string>()), 0, &detail) ==
          kParseErrorInvalid);
    CHECK(detail.find("no record") != std::string::npos);

    CHECK(check(nonBookPalmFixture(), 0, &detail) == kParseErrorInvalid);
    CHECK(detail.find("not a book") != std::string::npos);
    // The right type with the wrong creator is not a book either.
    CHECK(check(buildPalmDatabase("X", "BOOK", "ABCD", std::vector<std::string>(1, "x")), 0, 0) ==
          kParseErrorInvalid);
    CHECK(check(buildPalmDatabase("X", "TEXt", "MOBI", std::vector<std::string>(1, "x")), 0, 0) ==
          kParseErrorInvalid);
}

TEST_CASE("palmdb: the long name is cut at 32 bytes and at the first NUL")
{
    PalmDatabase db;
    REQUIRE(check(palmDocFixture(std::string(40, 'n'), "text"), &db) == kParseOk);
    CHECK(db.name == std::string(31, 'n'));
}

TEST_CASE("palmdb: record 0 says DRM, compression and text limits")
{
    std::string detail;
    const std::string drm = mobi6Fixture("\xFF\xD8\xFF\xE0 image", true);
    PalmDatabase db;
    REQUIRE(check(drm, &db) == kParseOk);
    CHECK(checkRecord0(bytes(drm) + db.record0Offset, kRecord0HeaderBytes, db, &detail) == kParseErrorDrm);
    CHECK(detail.find("DRM") != std::string::npos);

    const std::string huge = hugeTextFixture();
    REQUIRE(check(huge, &db) == kParseOk);
    CHECK(checkRecord0(bytes(huge) + db.record0Offset, kRecord0HeaderBytes, db, &detail) ==
          kParseErrorTooLarge);

    std::string good = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    const unsigned long at = offsetOfRecord0(good);
    REQUIRE(check(good, &db) == kParseOk);
    CHECK(checkRecord0(bytes(good) + at, kRecord0HeaderBytes - 1, db, &detail) == kParseErrorInvalid);
    CHECK(checkRecord0(0, 0, db, &detail) == kParseErrorInvalid);

    std::string unknown = good;
    unknown[at] = '\x12';                     // compression 0x1201
    CHECK(checkRecord0(bytes(unknown) + at, kRecord0HeaderBytes, db, &detail) == kParseErrorInvalid);
    CHECK(detail.find("compression") != std::string::npos);

    std::string huff = good;
    huff[at] = '\x44';                        // 17480: HUFF/CDIC is a known compression
    huff[at + 1] = '\x48';
    CHECK(checkRecord0(bytes(huff) + at, kRecord0HeaderBytes, db, 0) == kParseOk);

    std::string noText = good;
    noText[at + 8] = 0;
    noText[at + 9] = 0;
    CHECK(checkRecord0(bytes(noText) + at, kRecord0HeaderBytes, db, &detail) == kParseErrorInvalid);
    std::string tooManyText = good;
    tooManyText[at + 9] = 3;                  // 3 text records in a database of 3 records
    CHECK(checkRecord0(bytes(tooManyText) + at, kRecord0HeaderBytes, db, &detail) == kParseErrorInvalid);

    PalmDatabase shortRecord = db;
    shortRecord.record0Size = 4;
    CHECK(checkRecord0(bytes(good) + at, kRecord0HeaderBytes, shortRecord, &detail) == kParseErrorInvalid);
}

TEST_CASE("palmdb: palmListBytes needs a whole header")
{
    const std::string mobi = mobi6Fixture("\xFF\xD8\xFF\xE0 image");
    CHECK(palmListBytes(bytes(mobi), mobi.size()) == 78 + 3 * 8);
    CHECK(palmListBytes(bytes(mobi), 77) == 0);
    CHECK(palmListBytes(0, 100) == 0);
    CHECK(palmListBytes(bytes(hugeRecordCountFixture()), 78) == 78 + 65535 * 8);
}

TEST_CASE("palmdb: the PalmDOC title comes from the database name")
{
    CHECK(palmDocTitle("My_Old  Book") == "My Old Book");
    CHECK(palmDocTitle("Caf\xC3\xA9") == "Caf\xC3\xA9");          // valid UTF-8 stays
    CHECK(palmDocTitle("Caf\xE9") == "Caf\xC3\xA9");              // Windows-1252 e acute
    CHECK(palmDocTitle("  \t ") == "");
    CHECK(palmDocTitle("") == "");
    CHECK(palmDocTitle(std::string(600, 'x')).size() == 500);      // bounded like a title
}

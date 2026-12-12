#include "doctest.h"

#include <string>

#include "core/metadatamerge.h"
#include "core/metadatapolicy.h"

using namespace berryreader::core;

namespace {

EditableFields fields(const char *title, const char *author, const char *isbn, const char *language)
{
    EditableFields f;
    f.title = title;
    f.author = author;
    f.isbn = isbn;
    f.language = language;
    return f;
}

} // namespace

TEST_CASE("merge: field names, bits and accessors")
{
    CHECK(std::string(metadataFieldName(kMetadataTitle)) == "title");
    CHECK(std::string(metadataFieldName(kMetadataAuthor)) == "author");
    CHECK(std::string(metadataFieldName(kMetadataIsbn)) == "isbn");
    CHECK(std::string(metadataFieldName(kMetadataLanguage)) == "language");
    CHECK(std::string(metadataFieldName(kMetadataFieldCount)).empty());
    CHECK(fieldBit(kMetadataTitle) == 1u);
    CHECK(fieldBit(kMetadataLanguage) == 8u);
    EditableFields f;
    for (int i = 0; i < kMetadataFieldCount; ++i) {
        setFieldValue(&f, static_cast<MetadataField>(i), std::string(1, static_cast<char>('a' + i)));
    }
    CHECK(f.title == "a");
    CHECK(f.author == "b");
    CHECK(f.isbn == "c");
    CHECK(f.language == "d");
    CHECK(fieldValue(f, kMetadataLanguage) == "d");
}

TEST_CASE("merge: cleanEditedField applies the edit rules field by field")
{
    std::string out = "unchanged";
    CHECK(cleanEditedField(kMetadataTitle, "  ", &out) == kEditBadTitle);
    CHECK(out == "unchanged");
    CHECK(cleanEditedField(kMetadataTitle, " A  B ", &out) == kEditOk);
    CHECK(out == "A B");
    CHECK(cleanEditedField(kMetadataAuthor, "", &out) == kEditOk);
    CHECK(out.empty());
    CHECK(cleanEditedField(kMetadataIsbn, "978-0-14-032872-1", &out) == kEditOk);
    CHECK(out == "9780140328721");
    CHECK(cleanEditedField(kMetadataIsbn, "12345", &out) == kEditBadIsbn);
    CHECK(cleanEditedField(kMetadataLanguage, "en-US", &out) == kEditOk);
    CHECK(out == "en-US");
    CHECK(cleanEditedField(kMetadataLanguage, "e n!", &out) == kEditBadLanguage);
}

TEST_CASE("merge: proposals compare the stored and the proposed value in stored form")
{
    FieldProposal rows[kMetadataFieldCount];
    proposeFields(fields("Fox", "Roald  Dahl", "0-14-032872-6", ""), "author",
                  fields("Fantastic Mr Fox", "Roald Dahl", "0140328726", "en"), rows);
    CHECK(rows[kMetadataTitle].current == "Fox");
    CHECK(rows[kMetadataTitle].proposed == "Fantastic Mr Fox");
    CHECK(rows[kMetadataTitle].available);
    CHECK(rows[kMetadataTitle].differs);
    CHECK(rows[kMetadataTitle].suggested);
    CHECK_FALSE(rows[kMetadataTitle].locked);

    // Same value once cleaned: nothing to change, and the lock is shown.
    CHECK(rows[kMetadataAuthor].current == "Roald Dahl");
    CHECK(rows[kMetadataAuthor].locked);
    CHECK_FALSE(rows[kMetadataAuthor].differs);
    CHECK_FALSE(rows[kMetadataAuthor].suggested);

    CHECK(rows[kMetadataIsbn].current == "0140328726");
    CHECK_FALSE(rows[kMetadataIsbn].differs);

    CHECK(rows[kMetadataLanguage].current.empty());
    CHECK(rows[kMetadataLanguage].proposed == "en");
    CHECK(rows[kMetadataLanguage].suggested);
}

TEST_CASE("merge: a locked field is never pre-selected; a bad or empty proposal is not available")
{
    FieldProposal rows[kMetadataFieldCount];
    proposeFields(fields("Mine", "Me", "", "vi"), "title,language",
                  fields("Theirs", "", "12345", "e n!"), rows);
    CHECK(rows[kMetadataTitle].locked);
    CHECK(rows[kMetadataTitle].available);
    CHECK(rows[kMetadataTitle].differs);
    CHECK_FALSE(rows[kMetadataTitle].suggested);
    CHECK_FALSE(rows[kMetadataAuthor].available);   // empty: never "clear the field"
    CHECK_FALSE(rows[kMetadataAuthor].suggested);
    CHECK_FALSE(rows[kMetadataIsbn].available);     // invalid ISBN
    CHECK(rows[kMetadataIsbn].proposed.empty());
    CHECK_FALSE(rows[kMetadataLanguage].available); // invalid tag
    CHECK(rows[kMetadataLanguage].locked);
}

TEST_CASE("merge: only chosen fields change, through the edit rules")
{
    EditableFields merged;
    const EditableFields st = fields(" Fox ", "Dahl", "0-14-032872-6", "en");
    const EditableFields cand = fields("Fantastic  Mr Fox", "Roald Dahl", "978-0-14-032872-1", "vi");
    REQUIRE(mergeChosenFields(st, cand, fieldBit(kMetadataTitle) | fieldBit(kMetadataIsbn), &merged) == kEditOk);
    CHECK(merged.title == "Fantastic Mr Fox");
    CHECK(merged.author == "Dahl");
    CHECK(merged.isbn == "9780140328721");
    CHECK(merged.language == "en");

    REQUIRE(mergeChosenFields(st, cand, 0, &merged) == kEditOk);
    CHECK(merged.title == "Fox");   // the stored value in clean form
    CHECK(merged.isbn == "0140328726");
    CHECK_FALSE(hasEditedChanges(cleanStoredFields(st), merged));
}

TEST_CASE("merge: a chosen invalid value is refused and nothing is set")
{
    EditableFields merged = fields("keep", "", "", "");
    const EditableFields st = fields("Fox", "", "", "");
    CHECK(mergeChosenFields(st, fields("", "", "", ""), fieldBit(kMetadataTitle), &merged) == kEditBadTitle);
    CHECK(mergeChosenFields(st, fields("", "", "12345", ""), fieldBit(kMetadataIsbn), &merged) == kEditBadIsbn);
    CHECK(mergeChosenFields(st, fields("", "", "", "e n!"), fieldBit(kMetadataLanguage), &merged) == kEditBadLanguage);
    CHECK(merged.title == "keep");
}

TEST_CASE("merge: an empty chosen author or ISBN keeps the stored value")
{
    EditableFields merged;
    REQUIRE(mergeChosenFields(fields("Fox", "Dahl", "0140328726", ""), fields("", "", "", ""),
                              fieldBit(kMetadataAuthor) | fieldBit(kMetadataIsbn), &merged) == kEditOk);
    CHECK(merged.author == "Dahl");
    CHECK(merged.isbn == "0140328726");
}

TEST_CASE("merge: an odd stored value the user did not choose never blocks the change")
{
    EditableFields merged;
    // Stored ISBN and title that the edit rules would refuse.
    REQUIRE(mergeChosenFields(fields("", "", "12345", "e n!"), fields("New", "A", "", ""),
                              fieldBit(kMetadataAuthor), &merged) == kEditOk);
    CHECK(merged.author == "A");
    CHECK(merged.isbn == "12345");
    CHECK(merged.title.empty());
}

TEST_CASE("merge: the stored result is what a later unchanged Save keeps (carry-over #5)")
{
    EditableFields merged;
    REQUIRE(mergeChosenFields(fields("Fox", "", "", ""),
                              fields("  Fantastic\tMr Fox ", "Roald\x01 Dahl", "978-0-14-032872-1", "en"),
                              fieldBit(kMetadataTitle) | fieldBit(kMetadataAuthor) |
                                  fieldBit(kMetadataIsbn) | fieldBit(kMetadataLanguage),
                              &merged) == kEditOk);
    EditableFields again;
    REQUIRE(cleanEditedFields(merged, &again) == kEditOk);
    CHECK_FALSE(hasEditedChanges(cleanStoredFields(merged), again));
    CHECK(again.title == merged.title);
    CHECK(again.author == "Roald Dahl");
}

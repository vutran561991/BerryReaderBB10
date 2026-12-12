#include "doctest.h"

#include <string>

#include "core/epubpackage.h"
#include "core/metadatapolicy.h"
#include "core/rebuildpolicy.h"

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

TEST_CASE("edited fields are cleaned: control characters, runs of spaces and the ends")
{
    EditableFields clean;
    REQUIRE(cleanEditedFields(fields("  A \t Tale\n of  Two Cities ", "C.\x01 Dickens", "", ""), &clean) == kEditOk);
    CHECK(clean.title == "A Tale of Two Cities");
    CHECK(clean.author == "C. Dickens");
    CHECK(clean.isbn.empty());
    CHECK(clean.language.empty());
}

TEST_CASE("Vietnamese text is kept as typed")
{
    EditableFields clean;
    REQUIRE(cleanEditedFields(fields("Truy\xe1\xbb\x87n Ki\xe1\xbb\x81u", "Nguy\xe1\xbb\x85n Du", "", "vi"), &clean) == kEditOk);
    CHECK(clean.title == "Truy\xe1\xbb\x87n Ki\xe1\xbb\x81u");
    CHECK(clean.language == "vi");
}

TEST_CASE("the title is required, the author is not")
{
    EditableFields clean;
    CHECK(cleanEditedFields(fields("", "A", "", ""), &clean) == kEditBadTitle);
    CHECK(cleanEditedFields(fields(" \t\n\x01 ", "A", "", ""), &clean) == kEditBadTitle);
    CHECK(cleanEditedFields(fields("T", "", "", ""), &clean) == kEditOk);
    CHECK(clean.author.empty());
}

TEST_CASE("clean is untouched on a refusal")
{
    EditableFields clean = fields("keep", "keep", "keep", "keep");
    CHECK(cleanEditedFields(fields("", "", "", ""), &clean) == kEditBadTitle);
    CHECK(clean.title == "keep");
    CHECK(clean.language == "keep");
}

TEST_CASE("an ISBN is stored as digits when valid and refused otherwise")
{
    EditableFields clean;
    CHECK(cleanEditedFields(fields("T", "", "978-0-306-40615-7", ""), &clean) == kEditOk);
    CHECK(clean.isbn == "9780306406157");
    CHECK(cleanEditedFields(fields("T", "", "0 306 40615 2", ""), &clean) == kEditOk);
    CHECK(clean.isbn == "0306406152");
    CHECK(cleanEditedFields(fields("T", "", "0-8044-2957-x", ""), &clean) == kEditOk);
    CHECK(clean.isbn == "080442957X");
    CHECK(cleanEditedFields(fields("T", "", "9780306406158", ""), &clean) == kEditBadIsbn);   // check digit
    CHECK(cleanEditedFields(fields("T", "", "12345", ""), &clean) == kEditBadIsbn);
    CHECK(cleanEditedFields(fields("T", "", "<script>", ""), &clean) == kEditBadIsbn);
    CHECK(cleanEditedFields(fields("T", "", "9780306406157 and more", ""), &clean) == kEditBadIsbn);
}

TEST_CASE("a language is a plausible tag or empty")
{
    EditableFields clean;
    CHECK(cleanEditedFields(fields("T", "", "", "en-US"), &clean) == kEditOk);
    CHECK(clean.language == "en-US");
    CHECK(cleanEditedFields(fields("T", "", "", "  vi "), &clean) == kEditOk);
    CHECK(clean.language == "vi");
    CHECK(cleanEditedFields(fields("T", "", "", "1en"), &clean) == kEditBadLanguage);
    CHECK(cleanEditedFields(fields("T", "", "", "en US"), &clean) == kEditBadLanguage);
    CHECK(cleanEditedFields(fields("T", "", "", "en_US"), &clean) == kEditBadLanguage);
    CHECK(cleanEditedFields(fields("T", "", "", "<b>"), &clean) == kEditBadLanguage);
    CHECK(cleanEditedFields(fields("T", "", "", std::string(36, 'a').c_str()), &clean) == kEditBadLanguage);
    CHECK(cleanEditedFields(fields("T", "", "", std::string(35, 'a').c_str()), &clean) == kEditOk);
}

TEST_CASE("long text is cut to the limits on a character boundary")
{
    std::string longTitle;
    for (int i = 0; i < 400; ++i) {
        longTitle += "\xc4\x91";   // two bytes each
    }
    EditableFields clean;
    REQUIRE(cleanEditedFields(fields(longTitle.c_str(), longTitle.c_str(), "", ""), &clean) == kEditOk);
    CHECK(clean.title.size() <= kMaxTitleBytes);
    CHECK(clean.title.size() % 2 == 0);
    CHECK(clean.author.size() <= kMaxAuthorBytes);
}

TEST_CASE("only the fields that changed are locked, and old locks stay")
{
    const EditableFields before = fields("Old", "Ann", "", "en");
    CHECK(lockEditedFields("", before, before).empty());
    CHECK(lockEditedFields("", before, fields("New", "Ann", "", "en")) == "title");
    CHECK(lockEditedFields("", before, fields("New", "Bob", "9780306406157", "vi")) ==
          "title,author,isbn,language");
    CHECK(lockEditedFields("author", before, fields("New", "Ann", "", "en")) == "author,title");
    CHECK(lockEditedFields("title", before, fields("New", "Ann", "", "en")) == "title");
    CHECK(lockEditedFields(" Title ", before, fields("New", "Ann", "", "en")) == " Title ");
    CHECK(lockEditedFields("future_field", before, fields("Old", "Ann", "", "vi")) == "future_field,language");
}

TEST_CASE("hasEditedChanges decides on the values, not on the lock list")
{
    const EditableFields before = fields("Old", "Ann", "", "en");
    CHECK_FALSE(hasEditedChanges(before, before));
    CHECK(hasEditedChanges(before, fields("New", "Ann", "", "en")));
    CHECK(hasEditedChanges(before, fields("Old", "Bob", "", "en")));
    CHECK(hasEditedChanges(before, fields("Old", "Ann", "9780306406157", "en")));
    CHECK(hasEditedChanges(before, fields("Old", "Ann", "", "vi")));
    CHECK(hasEditedChanges(before, fields("Old", "", "", "en")));
    CHECK(hasEditedChanges(fields("", "", "", ""), fields("T", "", "", "")));
}

TEST_CASE("a second edit of an already locked field is still a change")
{
    // First save: A -> B locks the title.
    const EditableFields first = fields("A", "Ann", "", "en");
    const EditableFields second = fields("B", "Ann", "", "en");
    CHECK(hasEditedChanges(first, second));
    const std::string locked = lockEditedFields("", first, second);
    CHECK(locked == "title");
    // Second save: B -> C keeps the same lock list, but the value changed and must be written.
    const EditableFields third = fields("C", "Ann", "", "en");
    CHECK(lockEditedFields(locked, second, third) == locked);
    CHECK(hasEditedChanges(second, third));
    // Saving C again changes nothing.
    CHECK_FALSE(hasEditedChanges(third, third));
}

namespace {

bool sameFields(const EditableFields &a, const EditableFields &b)
{
    return a.title == b.title && a.author == b.author && a.isbn == b.isbn && a.language == b.language;
}

} // namespace

TEST_CASE("cleanEditedFields is idempotent: cleaning a clean value changes nothing")
{
    const EditableFields inputs[] = {
        fields("  A \t Tale\n of  Two Cities ", "C.\x01 Dickens", "", ""),
        fields("Truy\xe1\xbb\x87n Ki\xe1\xbb\x81u", "Nguy\xe1\xbb\x85n Du", "978-0-306-40615-7", "vi"),
        fields("T", "", "ISBN 0-306-40615-2", " en-US "),
        fields("T", "", "0-8044-2957-x", "zh-Hant-TW"),
        fields(std::string(600, 'a').c_str(), std::string(600, 'b').c_str(), "", "")
    };
    for (std::size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        EditableFields once;
        REQUIRE(cleanEditedFields(inputs[i], &once) == kEditOk);
        EditableFields twice;
        REQUIRE(cleanEditedFields(once, &twice) == kEditOk);
        CHECK(sameFields(once, twice));
        // For accepted input the stored-value cleaning gives the same values.
        CHECK(sameFields(cleanStoredFields(inputs[i]), once));
        CHECK(sameFields(cleanStoredFields(once), once));
    }
}

TEST_CASE("cleanStoredFields never refuses and is idempotent")
{
    // Values cleanEditedFields would refuse keep their cleaned text.
    const EditableFields stored = fields("  ", " Ann  Lee ", " not an isbn ", "e n");
    const EditableFields out = cleanStoredFields(stored);
    CHECK(out.title.empty());
    CHECK(out.author == "Ann Lee");
    CHECK(out.isbn == "not an isbn");
    CHECK(out.language == "e n");
    CHECK(sameFields(cleanStoredFields(out), out));
    CHECK(sameFields(cleanStoredFields(fields("", "", "", "")), fields("", "", "", "")));
}

TEST_CASE("an unchanged Save of a book whose stored values are not in clean form writes nothing")
{
    // As a parse may store them: an ISBN with hyphens, runs of spaces, a padded language.
    const EditableFields stored = fields("A  Tale", " Ann ", "978-0-306-40615-7", " en ");
    // The page shows the stored values; Save sends them back unchanged.
    EditableFields clean;
    REQUIRE(cleanEditedFields(stored, &clean) == kEditOk);
    CHECK(hasEditedChanges(stored, clean));   // the raw comparison would write and lock
    const EditableFields before = cleanStoredFields(stored);
    CHECK_FALSE(hasEditedChanges(before, clean));
    CHECK(lockEditedFields("", before, clean).empty());
    // A real change is still seen, and only that field is locked.
    EditableFields edited;
    REQUIRE(cleanEditedFields(fields("A  Tale", " Ann ", "978-0-306-40615-7", "vi"), &edited) == kEditOk);
    CHECK(hasEditedChanges(before, edited));
    CHECK(lockEditedFields("", before, edited) == "language");
}

TEST_CASE("the locked names are the ones the rebuild reads")
{
    const std::string locked = lockEditedFields("", fields("a", "a", "", "a"), fields("b", "b", "9780306406157", "b"));
    CHECK(isMetadataFieldLocked(locked, kFieldTitle));
    CHECK(isMetadataFieldLocked(locked, kFieldAuthor));
    CHECK(isMetadataFieldLocked(locked, kFieldIsbn));
    CHECK(isMetadataFieldLocked(locked, kFieldLanguage));
}

TEST_CASE("hasLockedFields sees any of the four names")
{
    CHECK_FALSE(hasLockedFields(""));
    CHECK_FALSE(hasLockedFields("future_field"));
    CHECK(hasLockedFields("title"));
    CHECK(hasLockedFields("x,language"));
    CHECK(hasLockedFields("author"));
    CHECK(hasLockedFields("isbn"));
}

TEST_CASE("a book can be edited in every state")
{
    CHECK(isBookEditable(kBookReady));
    CHECK(isBookEditable(kBookFailed));
    CHECK(isBookEditable(kBookPaused));
    CHECK(isBookEditable(kBookQueued));
    CHECK(isBookEditable(kBookProcessing));
}

TEST_CASE("cover formats and sizes")
{
    CHECK(isAcceptableCoverFormat("jpeg"));
    CHECK(isAcceptableCoverFormat("PNG"));
    CHECK(isAcceptableCoverFormat("gif"));
    CHECK_FALSE(isAcceptableCoverFormat("svg"));
    CHECK_FALSE(isAcceptableCoverFormat("bmp"));
    CHECK_FALSE(isAcceptableCoverFormat(""));
    CHECK_FALSE(isAcceptableCoverFileSize(0));
    CHECK_FALSE(isAcceptableCoverFileSize(-1));
    CHECK(isAcceptableCoverFileSize(1));
    CHECK(isAcceptableCoverFileSize(kMaxUserCoverFileBytes));
    CHECK_FALSE(isAcceptableCoverFileSize(kMaxUserCoverFileBytes + 1));
}

TEST_CASE("every result has a stable name")
{
    CHECK(std::string(bookEditResultName(kEditOk)) == "ok");
    CHECK(std::string(bookEditResultName(kEditNoSuchBook)) == "no_such_book");
    CHECK(std::string(bookEditResultName(kEditBookBusy)) == "book_busy");
    CHECK(std::string(bookEditResultName(kEditBadTitle)) == "bad_title");
    CHECK(std::string(bookEditResultName(kEditBadIsbn)) == "bad_isbn");
    CHECK(std::string(bookEditResultName(kEditBadLanguage)) == "bad_language");
    CHECK(std::string(bookEditResultName(kEditBadImage)) == "bad_image");
    CHECK(std::string(bookEditResultName(kEditDatabase)) == "database");
    CHECK(std::string(bookEditResultName(kEditFiles)) == "files");
    CHECK(std::string(bookEditResultName(static_cast<BookEditResult>(99))) == "unknown");
}

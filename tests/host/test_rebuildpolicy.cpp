#include "doctest.h"

#include <string>

#include "core/rebuildpolicy.h"

using namespace berryreader::core;

TEST_CASE("a field is locked only when it is listed")
{
    CHECK(isMetadataFieldLocked("title", kFieldTitle));
    CHECK(isMetadataFieldLocked("title,author", kFieldAuthor));
    CHECK(isMetadataFieldLocked("isbn,title,language", kFieldLanguage));
    CHECK_FALSE(isMetadataFieldLocked("title,author", kFieldIsbn));
    CHECK_FALSE(isMetadataFieldLocked("", kFieldTitle));
}

TEST_CASE("the list ignores spaces and ASCII case, and never matches part of a name")
{
    CHECK(isMetadataFieldLocked(" Title , AUTHOR ", kFieldTitle));
    CHECK(isMetadataFieldLocked(" Title , AUTHOR ", kFieldAuthor));
    CHECK_FALSE(isMetadataFieldLocked("titles", kFieldTitle));
    CHECK_FALSE(isMetadataFieldLocked("subtitle", kFieldTitle));
    CHECK_FALSE(isMetadataFieldLocked(",,", kFieldTitle));
}

TEST_CASE("an empty field name is never locked")
{
    CHECK_FALSE(isMetadataFieldLocked("title,,author", ""));
    CHECK_FALSE(isMetadataFieldLocked("title", "  "));
}

TEST_CASE("user and Open Library covers are protected, the others are not")
{
    CHECK(isCoverProtected("user"));
    CHECK(isCoverProtected("openlibrary"));
    CHECK_FALSE(isCoverProtected("embedded"));
    CHECK_FALSE(isCoverProtected("none"));
    CHECK_FALSE(isCoverProtected(""));
}

TEST_CASE("the cover source after a rebuild follows the protection rule")
{
    CHECK(coverSourceAfterRebuild("user", true) == "user");
    CHECK(coverSourceAfterRebuild("user", false) == "user");
    CHECK(coverSourceAfterRebuild("openlibrary", false) == "openlibrary");
    CHECK(coverSourceAfterRebuild("embedded", true) == "embedded");
    CHECK(coverSourceAfterRebuild("embedded", false) == "none");
    CHECK(coverSourceAfterRebuild("none", true) == "embedded");
    CHECK(coverSourceAfterRebuild("none", false) == "none");
}

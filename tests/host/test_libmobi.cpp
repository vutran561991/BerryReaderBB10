#include "doctest.h"

#include <cstring>

#include "libmobi_version.h"
#include "mobi.h"

// The vendored libmobi builds on the host from the same sources and options header as the
// device library. These checks only prove the build and the pinned version.

TEST_CASE("libmobi: reports the pinned release")
{
    REQUIRE(mobi_version() != 0);
    CHECK(std::strcmp(mobi_version(), BERRYREADER_LIBMOBI_VERSION) == 0);
}

TEST_CASE("libmobi: init and free, missing file refused")
{
    MOBIData *data = mobi_init();
    REQUIRE(data != 0);
    CHECK(mobi_load_filename(data, "this-file-does-not-exist.mobi") == MOBI_FILE_NOT_FOUND);
    mobi_free(data);
}

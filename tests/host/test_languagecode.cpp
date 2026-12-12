#include "doctest.h"

#include "core/languagecode.h"

using berryreader::core::normalizeLanguageSetting;
using berryreader::core::resolveUiLanguage;

TEST_CASE("normalizeLanguageSetting keeps supported values")
{
    CHECK(normalizeLanguageSetting("system") == "system");
    CHECK(normalizeLanguageSetting("en") == "en");
    CHECK(normalizeLanguageSetting("vi") == "vi");
}

TEST_CASE("normalizeLanguageSetting maps missing or unknown values to system")
{
    CHECK(normalizeLanguageSetting("") == "system");
    CHECK(normalizeLanguageSetting("fr") == "system");
    CHECK(normalizeLanguageSetting("VI") == "system");
    CHECK(normalizeLanguageSetting("vi_VN") == "system");
}

TEST_CASE("explicit setting wins over the device locale")
{
    CHECK(resolveUiLanguage("en", "vi_VN") == "en");
    CHECK(resolveUiLanguage("vi", "en_US") == "vi");
    CHECK(resolveUiLanguage("vi", "") == "vi");
}

TEST_CASE("system setting follows a Vietnamese device locale")
{
    CHECK(resolveUiLanguage("system", "vi") == "vi");
    CHECK(resolveUiLanguage("system", "vi_VN") == "vi");
    CHECK(resolveUiLanguage("system", "vi-VN") == "vi");
    CHECK(resolveUiLanguage("system", "VI_vn") == "vi");
    CHECK(resolveUiLanguage("system", "vi_VN.UTF-8") == "vi");
}

TEST_CASE("system setting falls back to English for other or unknown locales")
{
    CHECK(resolveUiLanguage("system", "en_US") == "en");
    CHECK(resolveUiLanguage("system", "fr_FR") == "en");
    CHECK(resolveUiLanguage("system", "") == "en");
    CHECK(resolveUiLanguage("system", "C") == "en");
    // "vie" is not "vi": only the exact primary subtag counts.
    CHECK(resolveUiLanguage("system", "vie") == "en");
}

TEST_CASE("unknown setting behaves like system")
{
    CHECK(resolveUiLanguage("garbage", "vi_VN") == "vi");
    CHECK(resolveUiLanguage("", "de_DE") == "en");
}

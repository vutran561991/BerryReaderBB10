#ifndef BERRYREADER_CORE_LANGUAGECODE_H
#define BERRYREADER_CORE_LANGUAGECODE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers), so it
// builds with qcc for the device and with the host compiler for unit tests.

#include <string>

namespace berryreader {
namespace core {

/** Language setting value meaning "follow the device language". */
extern const char *const kLanguageSystem;
/** English, the default and fallback UI language (the source language of all strings). */
extern const char *const kLanguageEnglish;
/** Vietnamese UI language. */
extern const char *const kLanguageVietnamese;

/**
 * Returns the stored setting if it is one of "system", "en" or "vi";
 * otherwise "system". Used when reading a value that may be missing or corrupt.
 */
std::string normalizeLanguageSetting(const std::string &setting);

/**
 * Resolves the UI language to load.
 *
 * @param setting      user setting ("system", "en", "vi"; anything else counts as "system")
 * @param systemLocale device locale name, e.g. "vi_VN", "vi-VN", "en_US" or "" when unknown
 * @return "vi" or "en"; English for every unsupported locale
 */
std::string resolveUiLanguage(const std::string &setting, const std::string &systemLocale);

} // namespace core
} // namespace berryreader

#endif

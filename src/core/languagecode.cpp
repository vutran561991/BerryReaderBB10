#include "languagecode.h"

namespace berryreader {
namespace core {

const char *const kLanguageSystem = "system";
const char *const kLanguageEnglish = "en";
const char *const kLanguageVietnamese = "vi";

namespace {

char asciiLower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// The primary language subtag: everything before the first '_', '-' or '.',
// lower-cased ("vi_VN" -> "vi", "EN-us" -> "en", "C.UTF-8" -> "c").
std::string primaryLanguage(const std::string &locale)
{
    std::string result;
    for (std::string::size_type i = 0; i < locale.size(); ++i) {
        const char c = locale[i];
        if (c == '_' || c == '-' || c == '.' || c == '@') {
            break;
        }
        result += asciiLower(c);
    }
    return result;
}

} // namespace

std::string normalizeLanguageSetting(const std::string &setting)
{
    if (setting == kLanguageEnglish || setting == kLanguageVietnamese) {
        return setting;
    }
    return kLanguageSystem;
}

std::string resolveUiLanguage(const std::string &setting, const std::string &systemLocale)
{
    const std::string normalized = normalizeLanguageSetting(setting);
    if (normalized != kLanguageSystem) {
        return normalized;
    }
    return primaryLanguage(systemLocale) == kLanguageVietnamese ? kLanguageVietnamese
                                                                : kLanguageEnglish;
}

} // namespace core
} // namespace berryreader

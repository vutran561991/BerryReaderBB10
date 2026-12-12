#include "fontcatalog.h"

#include "epubpackage.h"

namespace berryreader {
namespace core {

const char *const kSystemFontId = "system";
const char *const kDefaultFontId = "literata";
const char *const kCustomFontPrefix = "custom-";

namespace {

// Files as published upstream (THIRD_PARTY.md); each folder also holds OFL.txt.
const BuiltInFont kBuiltIns[] = {
    { "literata", "Literata", "literata", "Literata-Regular.ttf", "Literata-Italic.ttf",
      "Literata-Bold.ttf", "Literata-BoldItalic.ttf", "serif" },
    { "noto-serif", "Noto Serif", "noto-serif", "NotoSerif-Regular.ttf", "NotoSerif-Italic.ttf",
      "NotoSerif-Bold.ttf", "NotoSerif-BoldItalic.ttf", "serif" },
    { "noto-sans", "Noto Sans", "noto-sans", "NotoSans-Regular.ttf", "NotoSans-Italic.ttf",
      "NotoSans-Bold.ttf", "NotoSans-BoldItalic.ttf", "sans-serif" }
};
const std::size_t kBuiltInCount = sizeof(kBuiltIns) / sizeof(kBuiltIns[0]);
const std::size_t kCustomHexDigits = 32;

bool isHex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

char lowerAscii(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool contains(const std::vector<std::string> &list, const std::string &value)
{
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i] == value) {
            return true;
        }
    }
    return false;
}

bool endsWithNoCase(const std::string &text, const char *suffix)
{
    const std::string tail(suffix);
    if (text.size() < tail.size()) {
        return false;
    }
    for (std::size_t i = 0; i < tail.size(); ++i) {
        if (lowerAscii(text[text.size() - tail.size() + i]) != tail[i]) {
            return false;
        }
    }
    return true;
}

} // namespace

std::size_t builtInFontCount()
{
    return kBuiltInCount;
}

const BuiltInFont &builtInFontAt(std::size_t index)
{
    return kBuiltIns[index < kBuiltInCount ? index : 0];
}

const BuiltInFont *findBuiltInFont(const std::string &fontId)
{
    for (std::size_t i = 0; i < kBuiltInCount; ++i) {
        if (fontId == kBuiltIns[i].id) {
            return &kBuiltIns[i];
        }
    }
    return 0;
}

bool isCustomFontId(const std::string &fontId)
{
    const std::string prefix(kCustomFontPrefix);
    if (fontId.size() != prefix.size() + kCustomHexDigits || fontId.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    for (std::size_t i = prefix.size(); i < fontId.size(); ++i) {
        if (!isHex(fontId[i])) {
            return false;
        }
    }
    return true;
}

bool isKnownFontId(const std::string &fontId)
{
    return fontId == kSystemFontId || findBuiltInFont(fontId) != 0 || isCustomFontId(fontId);
}

std::string customFontIdFromUuid(const std::string &uuidText)
{
    std::string hex;
    for (std::size_t i = 0; i < uuidText.size(); ++i) {
        const char c = lowerAscii(uuidText[i]);
        if (c == '{' || c == '}' || c == '-') {
            continue;
        }
        if (!isHex(c) || hex.size() >= kCustomHexDigits) {
            return std::string();
        }
        hex.push_back(c);
    }
    return hex.size() == kCustomHexDigits ? kCustomFontPrefix + hex : std::string();
}

std::string resolveFontId(const std::string &wanted, const std::vector<std::string> &available)
{
    if (wanted == kSystemFontId) {
        return wanted;
    }
    if (isKnownFontId(wanted) && contains(available, wanted)) {
        return wanted;
    }
    return contains(available, kDefaultFontId) ? std::string(kDefaultFontId)
                                               : std::string(kSystemFontId);
}

FontFileKind fontFileKind(const std::string &fileName)
{
    if (endsWithNoCase(fileName, ".ttf")) {
        return kFontFileTtf;
    }
    if (endsWithNoCase(fileName, ".otf")) {
        return kFontFileOtf;
    }
    return kFontFileNone;
}

std::string customFontFileName(FontFileKind kind)
{
    switch (kind) {
    case kFontFileTtf: return "font.ttf";
    case kFontFileOtf: return "font.otf";
    case kFontFileNone: break;
    }
    return std::string();
}

std::string fontNameFromFileName(const std::string &fileName)
{
    std::string name = fileName;
    const std::string::size_type slash = name.find_last_of("/\\");
    if (slash != std::string::npos) {
        name.erase(0, slash + 1);
    }
    if (fontFileKind(name) != kFontFileNone) {
        name.erase(name.size() - 4);
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '_' || name[i] == '-') {
            name[i] = ' ';
        }
    }
    return cleanText(name, kMaxFontNameBytes);
}

} // namespace core
} // namespace berryreader

#include "fontface.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kMaxFontUrlBytes = 512;

bool isUrlChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '/' || c == '.' || c == '_' || c == '-';
}

} // namespace

bool isSafeFontUrl(const std::string &url)
{
    const std::string scheme("file:///");
    if (url.size() <= scheme.size() || url.size() > kMaxFontUrlBytes ||
        url.compare(0, scheme.size(), scheme) != 0 || url.find("..") != std::string::npos) {
        return false;
    }
    for (std::size_t i = scheme.size(); i < url.size(); ++i) {
        if (!isUrlChar(url[i])) {
            return false;
        }
    }
    return true;
}

FontSelection builtInFontSelection(const BuiltInFont &font, const std::string &fontsBaseUrl)
{
    FontSelection selection;
    selection.fontId = font.id;
    selection.generic = font.generic;
    const std::string folder = fontsBaseUrl + font.folder + "/";
    selection.faces.push_back(FontFace(folder + font.regular, false, false));
    selection.faces.push_back(FontFace(folder + font.italic, false, true));
    selection.faces.push_back(FontFace(folder + font.bold, true, false));
    selection.faces.push_back(FontFace(folder + font.boldItalic, true, true));
    return selection;
}

FontSelection customFontSelection(const std::string &fontId, const std::string &fileUrl)
{
    FontSelection selection;
    selection.fontId = fontId;
    selection.generic = "serif";
    selection.faces.push_back(FontFace(fileUrl, false, false));
    return selection;
}

FontSelection safeFontSelection(const FontSelection &selection)
{
    const bool known = findBuiltInFont(selection.fontId) != 0 || isCustomFontId(selection.fontId);
    bool safe = known && !selection.faces.empty() &&
                (selection.generic == "serif" || selection.generic == "sans-serif");
    for (std::size_t i = 0; safe && i < selection.faces.size(); ++i) {
        safe = isSafeFontUrl(selection.faces[i].url);
    }
    return safe ? selection : FontSelection();
}

} // namespace core
} // namespace berryreader

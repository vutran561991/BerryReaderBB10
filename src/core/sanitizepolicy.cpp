#include "sanitizepolicy.h"

#include <cstdlib>

#include "epubpackage.h"

namespace berryreader {
namespace core {

namespace {

const char *const kKeepTags[] = {
    "a", "abbr", "address", "article", "aside", "b", "bdi", "bdo", "big", "blockquote", "br",
    "caption", "center", "cite", "code", "col", "colgroup", "dd", "del", "dfn", "div", "dl",
    "dt", "em", "figcaption", "figure", "footer", "h1", "h2", "h3", "h4", "h5", "h6",
    "header", "hr", "i", "img", "ins", "kbd", "li", "mark", "nav", "ol", "p", "pre", "q",
    "rp", "rt", "ruby", "s", "samp", "section", "small", "span", "strike", "strong", "sub",
    "sup", "table", "tbody", "td", "tfoot", "th", "thead", "tr", "tt", "u", "ul", "var", "wbr"
};

const char *const kDropTags[] = {
    "script", "style", "noscript", "iframe", "frame", "frameset", "object", "embed", "applet",
    "audio", "video", "source", "track", "canvas", "svg", "math", "template", "input", "button",
    "select", "textarea", "option", "optgroup", "datalist", "link", "meta", "base", "title",
    "head", "param", "map", "area", "dialog", "portal", "xmp", "plaintext", "noembed",
    "noframes", "bgsound", "keygen", "output", "progress", "meter", "command", "menuitem",
    "image", "isindex"
};

const char *const kVoidTags[] = { "br", "hr", "img", "wbr", "col" };

template <std::size_t N>
bool inList(const char *const (&list)[N], const std::string &name)
{
    for (std::size_t i = 0; i < N; ++i) {
        if (name == list[i]) {
            return true;
        }
    }
    return false;
}

std::string lower(const std::string &text)
{
    std::string out(text);
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] >= 'A' && out[i] <= 'Z') {
            out[i] = static_cast<char>(out[i] - 'A' + 'a');
        }
    }
    return out;
}

bool isDigits(const std::string &text, std::size_t minLength, std::size_t maxLength)
{
    if (text.size() < minLength || text.size() > maxLength) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
    }
    return true;
}

bool isBlockWithAlign(const std::string &tag)
{
    return tag == "p" || tag == "div" || tag == "td" || tag == "th" || tag == "tr" ||
           tag == "table" || tag == "caption" || (tag.size() == 2 && tag[0] == 'h' &&
                                                  tag[1] >= '1' && tag[1] <= '6');
}

/** Control characters other than tab, LF and CR (and DEL) are never kept. */
bool isDroppedControl(unsigned char c)
{
    return (c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7f;
}

std::string padded(std::size_t value)
{
    std::string digits;
    do {
        digits.insert(digits.begin(), static_cast<char>('0' + value % 10));
        value /= 10;
    } while (value != 0);
    while (digits.size() < 4) {
        digits.insert(digits.begin(), '0');
    }
    return digits;
}

} // namespace

TagAction tagAction(const std::string &name)
{
    const std::string tag = lower(name);
    if (inList(kKeepTags, tag)) {
        return kTagKeep;
    }
    if (inList(kDropTags, tag)) {
        return kTagDrop;
    }
    return kTagUnwrap;
}

bool isVoidTag(const std::string &name)
{
    return inList(kVoidTags, lower(name));
}

AttributeKind attributeKind(const std::string &tag, const std::string &attr)
{
    if (attr == "id") {
        return kAttrId;
    }
    if (attr == "class") {
        return kAttrClass;
    }
    if (attr == "lang" || attr == "xml:lang") {
        return kAttrLang;
    }
    if (attr == "dir") {
        return kAttrDir;
    }
    if (attr == "title") {
        return kAttrTitle;
    }
    if (attr == "style") {
        return kAttrStyle;
    }
    if (tag == "a") {
        if (attr == "href") {
            return kAttrHref;
        }
        if (attr == "name") {
            return kAttrId;
        }
    }
    if (tag == "img") {
        if (attr == "src") {
            return kAttrSrc;
        }
        if (attr == "alt") {
            return kAttrAlt;
        }
        if (attr == "width" || attr == "height") {
            return kAttrLength;
        }
    }
    if ((tag == "td" || tag == "th") && (attr == "colspan" || attr == "rowspan")) {
        return kAttrSpan;
    }
    if ((tag == "col" || tag == "colgroup") && attr == "span") {
        return kAttrSpan;
    }
    if ((tag == "ol" && attr == "start") || (tag == "li" && attr == "value")) {
        return kAttrCount;
    }
    if (attr == "align" && isBlockWithAlign(tag)) {
        return kAttrAlign;
    }
    return kAttrDrop;
}

std::string cleanAttributeValue(AttributeKind kind, const std::string &value)
{
    switch (kind) {
    case kAttrId:
        return isSafeIdentifier(value) ? value : std::string();
    case kAttrClass:
        return cleanClassList(value);
    case kAttrLang: {
        const std::string tag = cleanText(value, 35);
        return isValidLanguageTag(tag) ? tag : std::string();
    }
    case kAttrDir: {
        const std::string dir = lower(cleanText(value, 8));
        return (dir == "ltr" || dir == "rtl" || dir == "auto") ? dir : std::string();
    }
    case kAttrTitle:
    case kAttrAlt:
        return cleanText(value, kMaxTitleAttributeBytes);
    case kAttrLength: {
        std::string number = cleanText(value, 8);
        const bool percent = !number.empty() && number[number.size() - 1] == '%';
        if (percent) {
            number.erase(number.size() - 1);
        }
        return isDigits(number, 1, 5) ? cleanText(value, 8) : std::string();
    }
    case kAttrSpan: {
        const std::string number = cleanText(value, 8);
        return (isDigits(number, 1, 3) && std::atoi(number.c_str()) >= 1 &&
                std::atoi(number.c_str()) <= 100) ? number : std::string();
    }
    case kAttrCount: {
        const std::string number = cleanText(value, 8);
        return isDigits(number, 1, 4) ? number : std::string();
    }
    case kAttrAlign: {
        const std::string align = lower(cleanText(value, 10));
        return (align == "left" || align == "right" || align == "center" || align == "justify")
                   ? align : std::string();
    }
    case kAttrDrop:
    case kAttrStyle:
    case kAttrHref:
    case kAttrSrc:
        break;
    }
    return std::string();
}

bool isSafeIdentifier(const std::string &text)
{
    if (text.empty() || text.size() > kMaxIdBytes) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') || c == '_' || c == '-' || c == '.' ||
                        c == ':' || c >= 0x80;
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string cleanClassList(const std::string &raw)
{
    std::string out;
    int tokens = 0;
    std::size_t i = 0;
    while (i < raw.size() && tokens < 20) {
        while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\n' ||
                                  raw[i] == '\r' || raw[i] == '\f')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < raw.size() && !(raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\n' ||
                                   raw[i] == '\r' || raw[i] == '\f')) {
            ++i;
        }
        const std::string token = raw.substr(start, i - start);
        if (!token.empty() && isSafeIdentifier(token)) {
            out += (out.empty() ? "" : " ") + token;
            ++tokens;
        }
    }
    return out;
}

std::string escapeText(const std::string &raw)
{
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (isDroppedControl(c)) {
            continue;
        }
        if (c == '&') {
            out += "&amp;";
        } else if (c == '<') {
            out += "&lt;";
        } else if (c == '>') {
            out += "&gt;";
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string escapeAttribute(const std::string &raw)
{
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (isDroppedControl(c)) {
            continue;
        }
        if (c == '&') {
            out += "&amp;";
        } else if (c == '<') {
            out += "&lt;";
        } else if (c == '>') {
            out += "&gt;";
        } else if (c == '"') {
            out += "&quot;";
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

bool fitWithin(int width, int height, int maxEdge, int *outWidth, int *outHeight)
{
    *outWidth = width;
    *outHeight = height;
    if (width <= 0 || height <= 0 || maxEdge <= 0 || (width <= maxEdge && height <= maxEdge)) {
        return false;
    }
    if (width >= height) {
        *outWidth = maxEdge;
        long long scaled = (static_cast<long long>(height) * maxEdge + width / 2) / width;
        *outHeight = scaled < 1 ? 1 : static_cast<int>(scaled);
    } else {
        *outHeight = maxEdge;
        long long scaled = (static_cast<long long>(width) * maxEdge + height / 2) / height;
        *outWidth = scaled < 1 ? 1 : static_cast<int>(scaled);
    }
    return true;
}

std::string chapterFileName(std::size_t spineIndex)
{
    return "chapters/" + padded(spineIndex) + ".html";
}

std::string imageFileName(std::size_t index, const std::string &extension)
{
    return "images/i" + padded(index) + "." + extension;
}

std::string stylesheetFileName(std::size_t index)
{
    return "css/s" + padded(index) + ".css";
}

} // namespace core
} // namespace berryreader

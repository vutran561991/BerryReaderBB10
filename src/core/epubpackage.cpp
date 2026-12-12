#include "epubpackage.h"

#include "zippolicy.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kMaxFragmentBytes = 200;
const std::size_t kMaxLanguageChars = 35;

bool isAlnumChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool isDigitChar(char c)
{
    return c >= '0' && c <= '9';
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/** Decodes %XX escapes; a '%' that is not followed by two hex digits stays as it is. */
std::string percentDecode(const std::string &text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 &&
            hexValue(text[i + 2]) >= 0) {
            out.push_back(static_cast<char>(hexValue(text[i + 1]) * 16 + hexValue(text[i + 2])));
            i += 2;
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

/**
 * True when a percent-decoded link holds a byte no link may carry: a control character
 * (a tab or new line inside a scheme name is ignored by URL parsers) or a backslash
 * (read as '/' by some URL parsers).
 */
bool hasUnsafeDecodedByte(const std::string &decoded)
{
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(decoded[i]);
        if (c < 0x20 || c == 0x7f || c == '\\') {
            return true;
        }
    }
    return false;
}

std::string extensionOf(const std::string &href)
{
    std::string name = href;
    const std::size_t cut = name.find_first_of("?#");
    if (cut != std::string::npos) {
        name.erase(cut);
    }
    const std::size_t slash = name.rfind('/');
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return std::string();
    }
    return foldAsciiCase(name.substr(dot + 1));
}

} // namespace

bool hasToken(const std::string &list, const std::string &token)
{
    std::size_t i = 0;
    while (i < list.size()) {
        while (i < list.size() && (list[i] == ' ' || list[i] == '\t' || list[i] == '\n' ||
                                   list[i] == '\r')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < list.size() && !(list[i] == ' ' || list[i] == '\t' || list[i] == '\n' ||
                                    list[i] == '\r')) {
            ++i;
        }
        if (i > start && list.compare(start, i - start, token) == 0) {
            return true;
        }
    }
    return false;
}

const OpfItem *findItemById(const OpfPackage &opf, const std::string &id)
{
    if (id.empty()) {
        return 0;
    }
    for (std::size_t i = 0; i < opf.manifest.size(); ++i) {
        if (opf.manifest[i].id == id) {
            return &opf.manifest[i];
        }
    }
    return 0;
}

std::string folderOf(const std::string &path)
{
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

bool resolveHref(const std::string &baseFile, const std::string &href, std::string *path,
                 std::string *fragment)
{
    std::string rest = href;
    std::string frag;
    const std::size_t hash = rest.find('#');
    if (hash != std::string::npos) {
        frag = rest.substr(hash + 1);
        rest.erase(hash);
    }
    const std::size_t query = rest.find('?');
    if (query != std::string::npos) {
        rest.erase(query);
    }
    if (rest.empty() || rest[0] == '/') {
        return false; // nothing to open, an absolute path or a network path ("//host")
    }
    std::size_t i = 0;
    while (i < rest.size() && (isAlnumChar(rest[i]) || rest[i] == '+' || rest[i] == '-' ||
                               rest[i] == '.')) {
        ++i;
    }
    if (i < rest.size() && rest[i] == ':') {
        return false; // a URL scheme: remote or special resources are never followed
    }

    // The scheme test above sees the raw text only; an escaped ':' ("javascript%3A") or an
    // escaped '/' that climbs back to the root ("..%2Fjavascript%3A...") appears after
    // decoding, so the decoded text is checked again below.
    const std::string decoded = percentDecode(rest);
    if (decoded.empty() || decoded[decoded.size() - 1] == '/') {
        return false; // a folder, not a file
    }
    if (hasUnsafeDecodedByte(decoded)) {
        return false;
    }
    const std::size_t lastSlash = decoded.rfind('/');
    const std::string lastPart = lastSlash == std::string::npos ? decoded
                                                                : decoded.substr(lastSlash + 1);
    if (lastPart == "." || lastPart == "..") {
        return false; // names a folder
    }
    const std::string folder = folderOf(baseFile);
    const std::string joined = folder.empty() ? decoded : folder + "/" + decoded;

    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= joined.size()) {
        std::size_t end = joined.find('/', start);
        if (end == std::string::npos) {
            end = joined.size();
        }
        const std::string part = joined.substr(start, end - start);
        if (part == "..") {
            if (parts.empty()) {
                return false; // climbs above the archive root
            }
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        start = end + 1;
    }
    std::string normalised;
    for (std::size_t p = 0; p < parts.size(); ++p) {
        if (p > 0) {
            normalised += "/";
        }
        normalised += parts[p];
    }
    // The result is used as a relative URL (a link href): a ':' in its first segment would
    // make it a scheme ("javascript:", "file:", "local:", "data:"). checkEntryName refuses
    // every ':' as well; this test states the URL rule here so it never depends on that.
    if (normalised.substr(0, normalised.find('/')).find(':') != std::string::npos) {
        return false;
    }
    std::string checked;
    bool isDirectory = false;
    if (normalised.empty() || checkEntryName(normalised, &checked, &isDirectory) != kZipOk ||
        isDirectory) {
        return false;
    }
    *path = checked;
    if (fragment != 0) {
        *fragment = cleanText(percentDecode(frag), kMaxFragmentBytes);
    }
    return true;
}

std::string cleanText(const std::string &raw, std::size_t maxBytes)
{
    std::string out;
    bool pendingSpace = false;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c < 0x20 || c == 0x7f || c == ' ') {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out.push_back(' ');
            pendingSpace = false;
        }
        out.push_back(static_cast<char>(c));
    }
    if (out.size() > maxBytes) {
        std::size_t cut = maxBytes;
        // Do not end inside a multi-byte character (continuation bytes are 10xxxxxx).
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        out.erase(cut);
        while (!out.empty() && out[out.size() - 1] == ' ') {
            out.erase(out.size() - 1);
        }
    }
    return out;
}

std::string normalizeIsbn(const std::string &identifier)
{
    std::string text = foldAsciiCase(cleanText(identifier, 100));
    if (text.compare(0, 4, "urn:") == 0) {
        text.erase(0, 4);
    }
    if (text.compare(0, 4, "isbn") == 0) {
        text.erase(0, 4);
    }
    std::string digits;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (digits.empty() && (c == ':' || c == ' ')) {
            continue; // the separator after the "isbn" label
        }
        if (c == '-' || c == ' ') {
            continue;
        }
        digits.push_back(c == 'x' ? 'X' : c);
    }
    if (digits.size() == 10) {
        int sum = 0;
        for (std::size_t i = 0; i < 10; ++i) {
            int value;
            if (digits[i] == 'X' && i == 9) {
                value = 10;
            } else if (isDigitChar(digits[i])) {
                value = digits[i] - '0';
            } else {
                return std::string();
            }
            sum += value * static_cast<int>(10 - i);
        }
        return sum % 11 == 0 ? digits : std::string();
    }
    if (digits.size() == 13) {
        int sum = 0;
        for (std::size_t i = 0; i < 13; ++i) {
            if (!isDigitChar(digits[i])) {
                return std::string();
            }
            sum += (digits[i] - '0') * (i % 2 == 0 ? 1 : 3);
        }
        const bool prefix = digits.compare(0, 3, "978") == 0 || digits.compare(0, 3, "979") == 0;
        return (sum % 10 == 0 && prefix) ? digits : std::string();
    }
    return std::string();
}

bool isValidLanguageTag(const std::string &tag)
{
    if (tag.empty() || tag.size() > kMaxLanguageChars) {
        return false;
    }
    const char first = tag[0];
    if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z'))) {
        return false;
    }
    for (std::size_t i = 0; i < tag.size(); ++i) {
        if (!isAlnumChar(tag[i]) && tag[i] != '-') {
            return false;
        }
    }
    return true;
}

std::string titleFromFileName(const std::string &fileName)
{
    std::string name = fileName;
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos && dot > 0 && name.size() - dot <= 6) {
        name.erase(dot);
    }
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '_') {
            name[i] = ' ';
        }
    }
    return cleanText(name, kMaxTitleBytes);
}

bool isDocumentItem(const std::string &mediaType, const std::string &href)
{
    const std::string type = foldAsciiCase(cleanText(mediaType, 100));
    if (type.empty()) {
        const std::string ext = extensionOf(href);
        return ext == "xhtml" || ext == "html" || ext == "htm";
    }
    return type == "application/xhtml+xml" || type == "text/html" ||
           type == "text/x-oeb1-document";
}

std::string coverMediaType(const std::string &mediaType, const std::string &href)
{
    const std::string type = foldAsciiCase(cleanText(mediaType, 100));
    if (type == "image/jpeg" || type == "image/jpg") {
        return "image/jpeg";
    }
    if (type == "image/png" || type == "image/gif") {
        return type;
    }
    if (!type.empty()) {
        return std::string();
    }
    const std::string ext = extensionOf(href);
    if (ext == "jpg" || ext == "jpeg") {
        return "image/jpeg";
    }
    if (ext == "png") {
        return "image/png";
    }
    if (ext == "gif") {
        return "image/gif";
    }
    return std::string();
}

std::string navDocumentPath(const OpfPackage &opf, const std::string &opfPath)
{
    for (std::size_t i = 0; i < opf.manifest.size(); ++i) {
        if (hasToken(opf.manifest[i].properties, "nav")) {
            std::string path;
            return resolveHref(opfPath, opf.manifest[i].href, &path, 0) ? path : std::string();
        }
    }
    return std::string();
}

std::string ncxDocumentPath(const OpfPackage &opf, const std::string &opfPath)
{
    const OpfItem *item = findItemById(opf, opf.spineTocId);
    for (std::size_t i = 0; i < opf.manifest.size() && item == 0; ++i) {
        if (foldAsciiCase(opf.manifest[i].mediaType) == "application/x-dtbncx+xml") {
            item = &opf.manifest[i];
        }
    }
    std::string path;
    if (item != 0 && resolveHref(opfPath, item->href, &path, 0)) {
        return path;
    }
    return std::string();
}

} // namespace core
} // namespace berryreader

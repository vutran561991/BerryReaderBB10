#include "openlibrary.h"

#include "epubpackage.h"
#include "zippolicy.h"

namespace berryreader {
namespace core {

const char *const kOpenLibraryHost = "openlibrary.org";
const char *const kOpenLibraryCoversHost = "covers.openlibrary.org";

namespace {

const char *const kHttpsPrefix = "https://";
const std::size_t kHttpsPrefixLength = 8;
/** Fields the search mapping reads; asking only for these keeps the answer small. */
const char *const kSearchFields = "key,title,author_name,first_publish_year,cover_i,language,edition_count";

std::string decimalText(unsigned long long value)
{
    std::string digits;
    do {
        digits.insert(digits.begin(), static_cast<char>('0' + value % 10));
        value /= 10;
    } while (value > 0);
    return digits;
}

bool isUrlByte(unsigned char c)
{
    return c > 0x20 && c < 0x7f && c != '\\';
}

/** Splits "https://host/path" into the host part (with an optional port) and the rest. */
bool splitHttpsUrl(const std::string &url, std::string *authority, std::string *rest)
{
    if (url.compare(0, kHttpsPrefixLength, kHttpsPrefix) != 0) {
        return false;
    }
    const std::size_t slash = url.find('/', kHttpsPrefixLength);
    if (slash == std::string::npos) {
        return false;
    }
    *authority = url.substr(kHttpsPrefixLength, slash - kHttpsPrefixLength);
    *rest = url.substr(slash);
    return true;
}

bool isAllowedAuthority(const std::string &authority)
{
    std::string host = foldAsciiCase(authority);
    const std::string port = ":443";
    if (host.size() > port.size() && host.compare(host.size() - port.size(), port.size(), port) == 0) {
        host.erase(host.size() - port.size());
    }
    return host == kOpenLibraryHost || host == kOpenLibraryCoversHost;
}

} // namespace

bool isAllowedOpenLibraryUrl(const std::string &url)
{
    for (std::size_t i = 0; i < url.size(); ++i) {
        if (!isUrlByte(static_cast<unsigned char>(url[i]))) {
            return false;
        }
    }
    std::string authority;
    std::string rest;
    return splitHttpsUrl(url, &authority, &rest) && isAllowedAuthority(authority);
}

std::string resolveRedirect(const std::string &base, const std::string &location)
{
    std::string target;
    if (location.compare(0, kHttpsPrefixLength, kHttpsPrefix) == 0) {
        target = location;
    } else if (!location.empty() && location[0] == '/' && location.compare(0, 2, "//") != 0) {
        std::string authority;
        std::string rest;
        if (!splitHttpsUrl(base, &authority, &rest)) {
            return std::string();
        }
        target = kHttpsPrefix + authority + location;
    }
    return isAllowedOpenLibraryUrl(target) ? target : std::string();
}

std::string percentEncode(const std::string &text)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string isbnLookupUrl(const std::string &isbn)
{
    const std::string digits = normalizeIsbn(isbn);
    if (digits.empty()) {
        return std::string();
    }
    return std::string(kHttpsPrefix) + kOpenLibraryHost + "/isbn/" + percentEncode(digits) + ".json";
}

std::string searchUrl(const std::string &title, const std::string &author)
{
    const std::string cleanTitle = cleanText(title, kMaxQueryTextBytes);
    if (cleanTitle.empty()) {
        return std::string();
    }
    std::string url = std::string(kHttpsPrefix) + kOpenLibraryHost + "/search.json?title=" +
                      percentEncode(cleanTitle);
    const std::string cleanAuthor = cleanText(author, kMaxQueryTextBytes);
    if (!cleanAuthor.empty()) {
        url += "&author=" + percentEncode(cleanAuthor);
    }
    url += std::string("&fields=") + percentEncode(kSearchFields);
    return url + "&limit=" + decimalText(kMaxLookupCandidates);
}

std::string coverImageUrl(long long coverId)
{
    if (coverId <= 0) {
        return std::string();
    }
    return std::string(kHttpsPrefix) + kOpenLibraryCoversHost + "/b/id/" +
           decimalText(static_cast<unsigned long long>(coverId)) + "-M.jpg?default=false";
}

std::vector<LookupStep> planLookup(const EditableFields &stored)
{
    std::vector<LookupStep> steps;
    LookupStep step;
    step.url = isbnLookupUrl(stored.isbn);
    if (!step.url.empty()) {
        step.kind = kStepIsbn;
        steps.push_back(step);
    }
    if (!cleanText(stored.author, kMaxQueryTextBytes).empty()) {
        step.url = searchUrl(stored.title, stored.author);
        if (!step.url.empty()) {
            step.kind = kStepTitleAuthor;
            steps.push_back(step);
        }
    }
    step.url = searchUrl(stored.title, std::string());
    if (!step.url.empty()) {
        step.kind = kStepTitle;
        steps.push_back(step);
    }
    return steps;
}

bool skipLookupStep(LookupStepKind kind, std::size_t searchResultsSoFar)
{
    return kind == kStepTitle && searchResultsSoFar > 0;
}

} // namespace core
} // namespace berryreader

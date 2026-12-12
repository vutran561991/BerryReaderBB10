#include "openlibrarymap.h"

#include <algorithm>
#include <set>

#include "epubpackage.h"
#include "zippolicy.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kMaxYearBytes = 40;
const std::size_t kMaxKeyBytes = 64;
const std::size_t kMaxSearchAuthors = 3;

/** Title or author text reduced for comparison: ASCII letters folded, other ASCII except digits dropped, non-ASCII kept. */
std::string comparable(const std::string &text)
{
    std::string out;
    const std::string folded = foldAsciiCase(text);
    for (std::size_t i = 0; i < folded.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(folded[i]);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out[out.size() - 1] != ' ') {
            out.push_back(' ');
        }
    }
    while (!out.empty() && out[out.size() - 1] == ' ') {
        out.erase(out.size() - 1);
    }
    return out;
}

/** Words of at least three bytes of comparable(text). */
std::set<std::string> words(const std::string &text)
{
    std::set<std::string> out;
    const std::string c = comparable(text);
    std::size_t start = 0;
    while (start < c.size()) {
        std::size_t end = c.find(' ', start);
        if (end == std::string::npos) {
            end = c.size();
        }
        if (end - start >= 3) {
            out.insert(c.substr(start, end - start));
        }
        start = end + 1;
    }
    return out;
}

int scoreOf(const MetadataCandidate &candidate, const EditableFields &stored)
{
    int score = candidate.fromIsbn ? 100 : 0;
    const std::string storedTitle = comparable(stored.title);
    const std::string title = comparable(candidate.fields.title);
    if (!storedTitle.empty() && title == storedTitle) {
        score += 40;
    } else if (!storedTitle.empty() && !title.empty() &&
               (title.find(storedTitle) != std::string::npos ||
                storedTitle.find(title) != std::string::npos)) {
        score += 20;
    }
    const std::set<std::string> storedWords = words(stored.author);
    const std::set<std::string> authorWords = words(candidate.fields.author);
    for (std::set<std::string>::const_iterator it = authorWords.begin(); it != authorWords.end(); ++it) {
        if (storedWords.count(*it) != 0) {
            score += 20;
            break;
        }
    }
    if (candidate.coverId > 0) {
        score += 5;
    }
    return score;
}

/** Orders by score, best first (std::stable_sort keeps equal ones in their order). */
bool higherScore(const MetadataCandidate &a, const MetadataCandidate &b)
{
    return a.score > b.score;
}

/** The first element of a JSON array that is a string, or "". */
std::string firstString(const JsonValue *array)
{
    if (!array || !array->isArray()) {
        return std::string();
    }
    for (std::size_t i = 0; i < array->size(); ++i) {
        if (array->at(i).isString()) {
            return array->at(i).text();
        }
    }
    return std::string();
}

/** The first valid ISBN among the strings of a JSON array, or "". */
std::string firstValidIsbn(const JsonValue *array)
{
    if (!array || !array->isArray()) {
        return std::string();
    }
    for (std::size_t i = 0; i < array->size(); ++i) {
        const std::string isbn = normalizeIsbn(array->at(i).text());
        if (!isbn.empty()) {
            return isbn;
        }
    }
    return std::string();
}

/** The first positive integer of a JSON array, or 0 (Open Library uses -1 for a removed cover). */
long long firstPositiveId(const JsonValue *array)
{
    if (!array || !array->isArray()) {
        return 0;
    }
    for (std::size_t i = 0; i < array->size(); ++i) {
        long long id = 0;
        if (array->at(i).toInteger(&id) && id > 0) {
            return id;
        }
    }
    return 0;
}

} // namespace

std::string languageFromMarcCode(const std::string &code)
{
    static const char *const table[][2] = {
        { "eng", "en" }, { "vie", "vi" }, { "fre", "fr" }, { "fra", "fr" }, { "ger", "de" },
        { "deu", "de" }, { "spa", "es" }, { "ita", "it" }, { "por", "pt" }, { "rus", "ru" },
        { "jpn", "ja" }, { "chi", "zh" }, { "zho", "zh" }, { "kor", "ko" }, { "dut", "nl" },
        { "nld", "nl" }, { "pol", "pl" }, { "swe", "sv" }, { "dan", "da" }, { "nor", "no" },
        { "fin", "fi" }, { "cze", "cs" }, { "ces", "cs" }, { "hun", "hu" }, { "gre", "el" },
        { "ell", "el" }, { "tur", "tr" }, { "ara", "ar" }, { "heb", "he" }, { "hin", "hi" },
        { "tha", "th" }, { "ind", "id" }, { "ukr", "uk" }, { "lat", "la" }
    };
    const std::string folded = foldAsciiCase(code);
    for (std::size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        if (folded == table[i][0]) {
            return table[i][1];
        }
    }
    return std::string();
}

bool mapEditionRecord(const JsonValue &root, const std::string &requestedIsbn,
                      MetadataCandidate *out)
{
    if (!root.isObject()) {
        return false;
    }
    MetadataCandidate c;
    c.fields.title = cleanText(root.stringMember("title"), kMaxTitleBytes);
    if (c.fields.title.empty()) {
        return false;
    }
    c.key = cleanText(root.stringMember("key"), kMaxKeyBytes);
    c.fields.isbn = firstValidIsbn(root.member("isbn_13"));
    if (c.fields.isbn.empty()) {
        c.fields.isbn = firstValidIsbn(root.member("isbn_10"));
    }
    if (c.fields.isbn.empty()) {
        c.fields.isbn = normalizeIsbn(requestedIsbn);
    }
    const JsonValue *languages = root.member("languages");
    if (languages && languages->isArray() && languages->size() > 0) {
        // {"key": "/languages/eng"}
        const std::string key = languages->at(0).stringMember("key");
        const std::size_t slash = key.rfind('/');
        c.fields.language = languageFromMarcCode(slash == std::string::npos ? key : key.substr(slash + 1));
    }
    c.coverId = firstPositiveId(root.member("covers"));
    c.year = cleanText(root.stringMember("publish_date"), kMaxYearBytes);
    c.editionCount = 1;
    c.fromIsbn = true;
    *out = c;
    return true;
}

std::size_t mapSearchResults(const JsonValue &root, std::size_t maxResults,
                             std::vector<MetadataCandidate> *out)
{
    const JsonValue *docs = root.member("docs");
    if (!docs || !docs->isArray()) {
        return 0;
    }
    std::size_t added = 0;
    for (std::size_t i = 0; i < docs->size() && added < maxResults; ++i) {
        const JsonValue &doc = docs->at(i);
        MetadataCandidate c;
        c.fields.title = cleanText(doc.stringMember("title"), kMaxTitleBytes);
        if (c.fields.title.empty()) {
            continue;
        }
        c.key = cleanText(doc.stringMember("key"), kMaxKeyBytes);
        const JsonValue *authors = doc.member("author_name");
        std::string author;
        std::size_t named = 0;
        for (std::size_t a = 0; authors && authors->isArray() && a < authors->size() &&
                                named < kMaxSearchAuthors; ++a) {
            const std::string name = cleanText(authors->at(a).text(), kMaxAuthorBytes);
            if (authors->at(a).isString() && !name.empty()) {
                author += (author.empty() ? "" : ", ") + name;
                ++named;
            }
        }
        c.fields.author = cleanText(author, kMaxAuthorBytes);
        const JsonValue *languages = doc.member("language");
        if (languages && languages->isArray() && languages->size() == 1) {
            c.fields.language = languageFromMarcCode(firstString(languages));
        }
        long long number = 0;
        const JsonValue *year = doc.member("first_publish_year");
        if (year && year->toInteger(&number) && number > 0 && number < 10000) {
            c.year = cleanText(year->text(), kMaxYearBytes);
        }
        const JsonValue *cover = doc.member("cover_i");
        if (cover && cover->toInteger(&number) && number > 0) {
            c.coverId = number;
        }
        const JsonValue *editions = doc.member("edition_count");
        if (editions && editions->toInteger(&number) && number > 0 && number < 1000000) {
            c.editionCount = static_cast<int>(number);
        }
        out->push_back(c);
        ++added;
    }
    return added;
}

void rankCandidates(const EditableFields &stored, std::vector<MetadataCandidate> *candidates)
{
    std::vector<MetadataCandidate> unique;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < candidates->size(); ++i) {
        MetadataCandidate c = (*candidates)[i];
        if (!c.key.empty() && !seen.insert(c.key).second) {
            continue;
        }
        c.score = scoreOf(c, stored);
        unique.push_back(c);
    }
    std::stable_sort(unique.begin(), unique.end(), higherScore);
    if (unique.size() > kMaxLookupCandidates) {
        unique.resize(kMaxLookupCandidates);
    }
    candidates->swap(unique);
}

} // namespace core
} // namespace berryreader

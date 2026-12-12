#include "rebuildpolicy.h"

namespace berryreader {
namespace core {

const char *const kFieldTitle = "title";
const char *const kFieldAuthor = "author";
const char *const kFieldIsbn = "isbn";
const char *const kFieldLanguage = "language";

namespace {

char lowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/** Lower-cases ASCII and trims spaces at both ends. */
std::string normalise(const std::string &text)
{
    std::string::size_type begin = 0;
    std::string::size_type end = text.size();
    while (begin < end && isSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    std::string out = text.substr(begin, end - begin);
    for (std::string::size_type i = 0; i < out.size(); ++i) {
        out[i] = lowerAscii(out[i]);
    }
    return out;
}

} // namespace

bool isMetadataFieldLocked(const std::string &lockedFields, const std::string &field)
{
    const std::string wanted = normalise(field);
    if (wanted.empty()) {
        return false;
    }
    std::string::size_type start = 0;
    for (;;) {
        const std::string::size_type comma = lockedFields.find(',', start);
        const std::string item = lockedFields.substr(
            start, comma == std::string::npos ? std::string::npos : comma - start);
        if (normalise(item) == wanted) {
            return true;
        }
        if (comma == std::string::npos) {
            return false;
        }
        start = comma + 1;
    }
}

bool isCoverProtected(const std::string &coverSource)
{
    return coverSource == "user" || coverSource == "openlibrary";
}

std::string coverSourceAfterRebuild(const std::string &current, bool coverWritten)
{
    if (isCoverProtected(current)) {
        return current;
    }
    return coverWritten ? "embedded" : "none";
}

} // namespace core
} // namespace berryreader

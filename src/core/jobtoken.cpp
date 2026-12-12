#include "jobtoken.h"

#include <cstddef>

#include "importpolicy.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kBookIdLength = 36;

std::string numberText(unsigned long value)
{
    std::string text;
    do {
        text.insert(text.begin(), static_cast<char>('0' + (value % 10)));
        value /= 10;
    } while (value != 0);
    return text;
}

/** Reads decimal digits at `*pos` (1 to 20 of them, no overflow); advances `*pos`. */
bool readNumber(const std::string &text, std::size_t *pos, unsigned long *out)
{
    unsigned long value = 0;
    std::size_t digits = 0;
    while (*pos < text.size() && text[*pos] >= '0' && text[*pos] <= '9') {
        const unsigned long digit = static_cast<unsigned long>(text[*pos] - '0');
        if (value > (static_cast<unsigned long>(-1) - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
        ++digits;
        ++*pos;
    }
    if (digits == 0) {
        return false;
    }
    *out = value;
    return true;
}

} // namespace

bool operator==(const JobToken &a, const JobToken &b)
{
    return a.jobId == b.jobId && a.sequence == b.sequence;
}

bool operator!=(const JobToken &a, const JobToken &b)
{
    return !(a == b);
}

bool isIssuedToken(const JobToken &token)
{
    return token.jobId != 0 && token.sequence != 0;
}

unsigned long nextRunSequence(unsigned long sequence)
{
    const unsigned long next = sequence + 1;  // unsigned: wraps to 0 at the maximum
    return next == 0 ? 1 : next;
}

TokenVerdict checkToken(bool jobExists, const JobToken &current, const JobToken &presented,
                        TokenOperation operation)
{
    (void)operation;  // same rule for every operation; the parameter documents the call site
    if (!jobExists || !isIssuedToken(presented)) {
        return kTokenNoJob;
    }
    return presented == current ? kTokenAccepted : kTokenStale;
}

std::string stagingFolderName(const std::string &bookId, const JobToken &token)
{
    if (!isValidBookId(bookId) || !isIssuedToken(token)) {
        return std::string();
    }
    return bookId + "-j" + numberText(token.jobId) + "s" + numberText(token.sequence);
}

bool parseStagingFolderName(const std::string &name, std::string *bookId, JobToken *token)
{
    if (name.size() < kBookIdLength + 5) {
        return false;
    }
    const std::string id = name.substr(0, kBookIdLength);
    if (!isValidBookId(id) || name[kBookIdLength] != '-' || name[kBookIdLength + 1] != 'j') {
        return false;
    }
    std::size_t pos = kBookIdLength + 2;
    unsigned long jobId = 0;
    unsigned long sequence = 0;
    if (!readNumber(name, &pos, &jobId) || pos >= name.size() || name[pos] != 's') {
        return false;
    }
    ++pos;
    if (!readNumber(name, &pos, &sequence) || pos != name.size()) {
        return false;
    }
    const JobToken parsed(jobId, sequence);
    if (!isIssuedToken(parsed)) {
        return false;
    }
    if (bookId) {
        *bookId = id;
    }
    if (token) {
        *token = parsed;
    }
    return true;
}

} // namespace core
} // namespace berryreader

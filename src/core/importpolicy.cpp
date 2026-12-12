#include "importpolicy.h"

namespace berryreader {
namespace core {

namespace {

const char *const kSupportedFormats[] = { "epub", "txt", "mobi", "prc", "azw3" };

/** Longest extension (bytes, without the dot) kept when a long name is shortened. */
const std::size_t kMaxKeptExtensionBytes = 10;

char lowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool isForbiddenNameChar(unsigned char c)
{
    if (c < 0x20 || c == 0x7f) {
        return true;
    }
    switch (c) {
    case '/': case '\\': case ':': case '*': case '?': case '"': case '<': case '>': case '|':
        return true;
    default:
        return false;
    }
}

/** The part after the last '/' or '\\'. */
std::string lastComponent(const std::string &name)
{
    const std::string::size_type slash = name.find_last_of("/\\");
    return slash == std::string::npos ? name : name.substr(slash + 1);
}

std::string trimDotsAndSpaces(const std::string &text)
{
    std::string::size_type begin = 0;
    std::string::size_type end = text.size();
    while (begin < end && (text[begin] == '.' || text[begin] == ' ')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == '.' || text[end - 1] == ' ')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/** Cuts `text` to at most `maxBytes` without splitting a UTF-8 sequence. */
std::string cutOnCharacter(const std::string &text, std::size_t maxBytes)
{
    if (text.size() <= maxBytes) {
        return text;
    }
    std::size_t cut = maxBytes;
    // Step back over continuation bytes (10xxxxxx) to the start of the cut character.
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    return text.substr(0, cut);
}

/** Lower-case extension without the dot, or "" when there is none. */
std::string extensionOf(const std::string &name)
{
    const std::string::size_type dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= name.size()) {
        return std::string();
    }
    std::string ext = name.substr(dot + 1);
    for (std::string::size_type i = 0; i < ext.size(); ++i) {
        ext[i] = lowerAscii(ext[i]);
    }
    return ext;
}

} // namespace

ImportError importErrorForParse(ParseError error)
{
    switch (error) {
    case kParseErrorDrm:
    case kParseErrorPassword:
        return kImportErrorProtected;
    case kParseErrorTooLarge:
        return kImportErrorTooLarge;
    case kParseErrorInvalid:
    case kParseErrorNoContent:
        return kImportErrorInvalidBook;
    case kParseOk:
    case kParseErrorUnpack:
    case kParseErrorCancelled:
    case kParseErrorThread:
        break;
    }
    return kImportErrorUnpack;
}

const char *importErrorName(ImportError error)
{
    switch (error) {
    case kImportErrorNone: return "none";
    case kImportErrorSourceUnreadable: return "source_unreadable";
    case kImportErrorSourceEmpty: return "source_empty";
    case kImportErrorUnsupportedFormat: return "unsupported_format";
    case kImportErrorNoSpace: return "no_space";
    case kImportErrorCopy: return "copy_failed";
    case kImportErrorDatabase: return "database_failed";
    case kImportErrorMove: return "move_failed";
    case kImportErrorProtected: return "protected";
    case kImportErrorTooLarge: return "too_large";
    case kImportErrorInvalidBook: return "invalid_book";
    case kImportErrorUnpack: return "unpack_failed";
    case kImportErrorNoSuchBook: return "no_such_book";
    case kImportErrorNoOriginal: return "no_original";
    }
    return "unknown";
}

long long requiredFreeBytes(long long sourceBytes)
{
    if (sourceBytes < 0) {
        return -1;
    }
    // Divide first so the multiplication cannot overflow for any file size.
    const long long margin = sourceBytes / 100 * kImportSpaceMarginPercent +
        (sourceBytes % 100 * kImportSpaceMarginPercent + 99) / 100;
    return sourceBytes + margin;
}

SpaceDecision checkFreeSpace(long long sourceBytes, long long availableBytes)
{
    if (availableBytes < 0) {
        return kSpaceUnknown;
    }
    const long long required = requiredFreeBytes(sourceBytes);
    if (required < 0 || availableBytes < required) {
        return kSpaceTooLittle;
    }
    return kSpaceOk;
}

int progressPercent(long long done, long long total)
{
    if (total <= 0 || done <= 0) {
        return 0;
    }
    if (done >= total) {
        return 100;
    }
    // Book files are far below the 9e16 bytes where done * 100 would overflow.
    return static_cast<int>(done * 100 / total);
}

std::string toHex(const unsigned char *data, std::size_t length)
{
    static const char kDigits[] = "0123456789abcdef";
    std::string text;
    text.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        text += kDigits[data[i] >> 4];
        text += kDigits[data[i] & 0x0F];
    }
    return text;
}

std::string bookFormatForName(const std::string &fileName)
{
    const std::string ext = extensionOf(lastComponent(fileName));
    for (unsigned i = 0; i < sizeof(kSupportedFormats) / sizeof(kSupportedFormats[0]); ++i) {
        if (ext == kSupportedFormats[i]) {
            return ext;
        }
    }
    return std::string();
}

std::string sanitizeFileName(const std::string &name)
{
    std::string clean = lastComponent(name);
    for (std::string::size_type i = 0; i < clean.size(); ++i) {
        if (isForbiddenNameChar(static_cast<unsigned char>(clean[i]))) {
            clean[i] = '_';
        }
    }
    clean = trimDotsAndSpaces(clean);

    std::string ext = extensionOf(clean);
    if (ext.size() > kMaxKeptExtensionBytes) {
        ext.clear();
    }
    std::string stem = clean;
    if (!ext.empty()) {
        stem = trimDotsAndSpaces(clean.substr(0, clean.size() - ext.size() - 1));
    }
    if (stem.empty()) {
        stem = "book";
    }
    const std::string suffix = ext.empty() ? std::string() : "." + ext;
    if (stem.size() + suffix.size() > kMaxStoredNameBytes) {
        // The stem starts with a character that is not a dot or space (trimmed above), so
        // it cannot become empty here.
        stem = trimDotsAndSpaces(cutOnCharacter(stem, kMaxStoredNameBytes - suffix.size()));
    }
    return stem + suffix;
}

bool isValidBookId(const std::string &id)
{
    if (id.size() != 36) {
        return false;
    }
    for (std::string::size_type i = 0; i < id.size(); ++i) {
        const bool dashPosition = (i == 8 || i == 13 || i == 18 || i == 23);
        if (dashPosition ? id[i] != '-' : !isHexDigit(id[i])) {
            return false;
        }
    }
    return true;
}

std::string bookFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "library/" + bookId : std::string();
}

std::string originalFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "library/" + bookId + "/original" : std::string();
}

std::string stagingFolderPath(const std::string &stagingId)
{
    return isValidBookId(stagingId) ? "tmp/import-" + stagingId : std::string();
}

std::string coverFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "covers/" + bookId : std::string();
}

std::string extractFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "tmp/extract-" + bookId : std::string();
}

std::string contentFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "library/" + bookId + "/content" : std::string();
}

std::string contentStagingFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "tmp/content-" + bookId : std::string();
}

bool isValidGenerationId(const std::string &generation)
{
    if (generation.empty() || generation.size() > 64) {
        return false;
    }
    for (std::string::size_type i = 0; i < generation.size(); ++i) {
        const char c = generation[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string optimizedFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "library/" + bookId + "/optimized" : std::string();
}

std::string optimizedGenerationPath(const std::string &bookId, const std::string &generation)
{
    return (isValidBookId(bookId) && isValidGenerationId(generation))
        ? "library/" + bookId + "/optimized/" + generation
        : std::string();
}

std::string layoutCacheFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "library/" + bookId + "/cache/layout" : std::string();
}

std::string bbifStagingFolderPath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "tmp/bbif-" + bookId : std::string();
}

} // namespace core
} // namespace berryreader

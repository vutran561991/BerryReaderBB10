#include "bbifvalidate.h"

#include <set>

#include "bbifformat.h"
#include "importpolicy.h"
#include "librarypaths.h"

namespace berryreader {
namespace core {

const char kBbifManifestName[] = "manifest.json";
const char kBbifIndexName[] = "content.idx";
const char kBbifContentName[] = "content.bin";
const char kBbifStylesName[] = "styles.bin";
const char kBbifTocName[] = "toc.json";
const char kBbifResourcesDir[] = "resources";

namespace {

const unsigned long long kMiB = 1024ULL * 1024ULL;

bool isHexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

char lowerHex(char c)
{
    return (c >= 'A' && c <= 'F') ? static_cast<char>(c - 'A' + 'a') : c;
}

} // namespace

BbifLimits::BbifLimits()
    : maxManifestBytes(16 * kMiB),
      maxIndexBytes(kBbifIndexHeaderBytes + kBbifIndexRecordBytes * kMaxBlocksPerBook),
      maxContentBytes(1024 * kMiB),
      maxStylesBytes(kBbifStylesHeaderBytes + kBbifStyleRecordBytes * kMaxBbifStyles),
      maxTocBytes(16 * kMiB),
      maxResourceBytes(32 * kMiB),
      maxTotalBytes(2048 * kMiB),
      maxResourceFiles(kMaxBbifResources)
{
}

const char *bbifErrorName(BbifError error)
{
    switch (error) {
    case kBbifOk: return "ok";
    case kBbifBadLocation: return "bad_location";
    case kBbifBadPath: return "bad_path";
    case kBbifSymlink: return "symlink";
    case kBbifUnexpectedName: return "unexpected_name";
    case kBbifDuplicateEntry: return "duplicate_entry";
    case kBbifWrongType: return "wrong_type";
    case kBbifFileTooLarge: return "file_too_large";
    case kBbifTooManyFiles: return "too_many_files";
    case kBbifTotalTooLarge: return "total_too_large";
    case kBbifMissingFile: return "missing_file";
    case kBbifDigestMismatch: return "digest_mismatch";
    case kBbifDigestInvalid: return "digest_invalid";
    case kBbifResourceMismatch: return "resource_mismatch";
    case kBbifStructureInvalid: return "structure_invalid";
    case kBbifUnreadable: return "unreadable";
    }
    return "unknown";
}

BbifFileKind classifyBbifPath(const std::string &path)
{
    if (path == kBbifManifestName) return kBbifFileManifest;
    if (path == kBbifIndexName) return kBbifFileIndex;
    if (path == kBbifContentName) return kBbifFileContent;
    if (path == kBbifStylesName) return kBbifFileStyles;
    if (path == kBbifTocName) return kBbifFileToc;
    const std::string prefix = std::string(kBbifResourcesDir) + "/";
    if (path.size() > prefix.size() && path.compare(0, prefix.size(), prefix) == 0 &&
        isSafePathComponent(path.substr(prefix.size()))) {
        return kBbifFileResource;
    }
    return kBbifFileUnknown;
}

BbifFolderValidator::BbifFolderValidator(const BbifLimits &limits)
    : m_limits(limits), m_error(kBbifOk), m_resourcesDirSeen(false), m_resourceFiles(0),
      m_totalBytes(0)
{
    for (int i = 0; i <= kBbifFileResource; ++i) {
        m_seen[i] = false;
    }
}

BbifError BbifFolderValidator::fail(BbifError error)
{
    if (m_error == kBbifOk) {
        m_error = error;
    }
    return m_error;
}

BbifError BbifFolderValidator::checkRoot(bool rootIsSymlink)
{
    return rootIsSymlink ? fail(kBbifSymlink) : m_error;
}

BbifError BbifFolderValidator::addEntry(const BbifEntry &entry)
{
    if (m_error != kBbifOk) {
        return m_error;
    }
    const PathCheck check = checkRelativePath(entry.path, entry.isSymlink);
    if (check == kPathSymlink) {
        return fail(kBbifSymlink);
    }
    if (check != kPathOk) {
        return fail(kBbifBadPath);
    }
    if (entry.path == kBbifResourcesDir) {
        if (!entry.isDirectory) {
            return fail(kBbifWrongType);
        }
        if (m_resourcesDirSeen) {
            return fail(kBbifDuplicateEntry);
        }
        m_resourcesDirSeen = true;
        return m_error;
    }
    const BbifFileKind kind = classifyBbifPath(entry.path);
    if (kind == kBbifFileUnknown) {
        return fail(kBbifUnexpectedName);
    }
    if (entry.isDirectory) {
        return fail(kBbifWrongType);
    }
    unsigned long long cap = 0;
    switch (kind) {
    case kBbifFileManifest: cap = m_limits.maxManifestBytes; break;
    case kBbifFileIndex: cap = m_limits.maxIndexBytes; break;
    case kBbifFileContent: cap = m_limits.maxContentBytes; break;
    case kBbifFileStyles: cap = m_limits.maxStylesBytes; break;
    case kBbifFileToc: cap = m_limits.maxTocBytes; break;
    default: cap = m_limits.maxResourceBytes; break;
    }
    if (kind == kBbifFileResource) {
        if (m_resourceFiles >= m_limits.maxResourceFiles) {
            return fail(kBbifTooManyFiles);
        }
        ++m_resourceFiles;
    } else {
        if (m_seen[kind]) {
            return fail(kBbifDuplicateEntry);
        }
        m_seen[kind] = true;
    }
    if (entry.size > cap) {
        return fail(kBbifFileTooLarge);
    }
    // Overflow-safe: compare against the room left instead of adding first.
    if (entry.size > m_limits.maxTotalBytes ||
        m_totalBytes > m_limits.maxTotalBytes - entry.size) {
        return fail(kBbifTotalTooLarge);
    }
    m_totalBytes += entry.size;
    return m_error;
}

BbifError BbifFolderValidator::finish()
{
    if (m_error != kBbifOk) {
        return m_error;
    }
    if (!m_seen[kBbifFileManifest] || !m_seen[kBbifFileIndex] || !m_seen[kBbifFileContent] ||
        !m_seen[kBbifFileStyles] || !m_seen[kBbifFileToc]) {
        return fail(kBbifMissingFile);
    }
    return m_error;
}

BbifError BbifFolderValidator::error() const
{
    return m_error;
}

unsigned long long BbifFolderValidator::totalBytes() const
{
    return m_totalBytes;
}

bool isSha256Hex(const std::string &text)
{
    if (text.size() != 64) {
        return false;
    }
    for (std::string::size_type i = 0; i < text.size(); ++i) {
        if (!isHexChar(text[i])) {
            return false;
        }
    }
    return true;
}

bool digestsEqual(const std::string &a, const std::string &b)
{
    if (!isSha256Hex(a) || !isSha256Hex(b)) {
        return false;
    }
    for (std::string::size_type i = 0; i < a.size(); ++i) {
        if (lowerHex(a[i]) != lowerHex(b[i])) {
            return false;
        }
    }
    return true;
}

BbifError compareDigests(const BbifDigests &stored, const BbifDigests &computed,
                         std::string *which)
{
    struct Pair {
        const char *name;
        const std::string *a;
        const std::string *b;
    };
    const Pair pairs[4] = {
        { "manifest", &stored.manifest, &computed.manifest },
        { "index", &stored.index, &computed.index },
        { "styles", &stored.styles, &computed.styles },
        { "toc", &stored.toc, &computed.toc }
    };
    for (int i = 0; i < 4; ++i) {
        if (!isSha256Hex(*pairs[i].a) || !isSha256Hex(*pairs[i].b)) {
            if (which) {
                *which = pairs[i].name;
            }
            return kBbifDigestInvalid;
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (!digestsEqual(*pairs[i].a, *pairs[i].b)) {
            if (which) {
                *which = pairs[i].name;
            }
            return kBbifDigestMismatch;
        }
    }
    return kBbifOk;
}

std::string bbifRootRelativePath()
{
    return "BBIF";
}

std::string bbifStagingRootRelativePath()
{
    return "BBIF/.staging";
}

std::string bbifBookRelativePath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "BBIF/" + bookId : std::string();
}

std::string bbifStagingRelativePath(const std::string &bookId)
{
    return isValidBookId(bookId) ? "BBIF/.staging/" + bookId : std::string();
}

BbifError compareResourceFiles(const std::vector<std::string> &manifestPaths,
                               const std::vector<std::string> &foundPaths)
{
    std::set<std::string> declared;
    for (std::size_t i = 0; i < manifestPaths.size(); ++i) {
        if (classifyBbifPath(manifestPaths[i]) != kBbifFileResource) {
            return kBbifBadPath;
        }
        if (!declared.insert(manifestPaths[i]).second) {
            return kBbifResourceMismatch;   // the same file declared twice
        }
    }
    std::set<std::string> found;
    for (std::size_t i = 0; i < foundPaths.size(); ++i) {
        if (!found.insert(foundPaths[i]).second) {
            return kBbifResourceMismatch;
        }
    }
    return declared == found ? kBbifOk : kBbifResourceMismatch;
}

namespace {

std::string lowerAscii(const std::string &text)
{
    std::string out = text;
    for (std::string::size_type i = 0; i < out.size(); ++i) {
        if (out[i] >= 'A' && out[i] <= 'Z') {
            out[i] = static_cast<char>(out[i] - 'A' + 'a');
        }
    }
    return out;
}

} // namespace

BbifError checkResourceHeader(const std::string &declaredMime, int declaredWidth, int declaredHeight,
                              const std::string &actualFormat, int actualWidth, int actualHeight,
                              long maxPixels)
{
    const std::string format = lowerAscii(actualFormat);
    const std::string mime = lowerAscii(declaredMime);
    const bool formatMatches =
        (mime == "image/jpeg" && (format == "jpeg" || format == "jpg")) ||
        (mime == "image/png" && format == "png") ||
        (mime == "image/gif" && format == "gif");
    if (!formatMatches) {
        return kBbifResourceMismatch;
    }
    if (actualWidth <= 0 || actualHeight <= 0 || actualWidth != declaredWidth ||
        actualHeight != declaredHeight) {
        return kBbifResourceMismatch;
    }
    // Both factors are positive ints: the product is checked in 64 bits.
    const long long pixels = static_cast<long long>(actualWidth) * static_cast<long long>(actualHeight);
    return pixels > static_cast<long long>(maxPixels) ? kBbifResourceMismatch : kBbifOk;
}

std::string bbifGenerationRelativePath(const std::string &bookId, const std::string &generation)
{
    if (!isValidBookId(bookId) || !isValidGenerationId(generation)) {
        return std::string();
    }
    return "BBIF/" + bookId + "/" + generation;
}

} // namespace core
} // namespace berryreader

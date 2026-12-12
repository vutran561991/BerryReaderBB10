#include "librarypaths.h"

#include "importpolicy.h"

namespace berryreader {
namespace core {

namespace {

bool isUnderRoot(const std::string &path, const std::string &root)
{
    const std::string base = normalizeFolderPath(root);
    if (base.empty() || path.compare(0, base.size(), base) != 0) {
        return false;
    }
    return base == "/" || path.size() == base.size() || path[base.size()] == '/';
}

bool hasParentComponent(const std::string &path)
{
    std::string::size_type start = 0;
    while (start <= path.size()) {
        std::string::size_type end = path.find('/', start);
        if (end == std::string::npos) {
            end = path.size();
        }
        const std::string part = path.substr(start, end - start);
        if (part == ".." || part == ".") {
            return true;
        }
        start = end + 1;
    }
    return false;
}

std::string parentOf(const std::string &path)
{
    const std::string::size_type slash = path.rfind('/');
    if (slash == std::string::npos) {
        return std::string();
    }
    return slash == 0 ? "/" : path.substr(0, slash);
}

} // namespace

bool isSafePathComponent(const std::string &name)
{
    if (name.empty() || name == "." || name == ".." || name.size() > kMaxPathComponentBytes) {
        return false;
    }
    for (std::string::size_type i = 0; i < name.size(); ++i) {
        if (name[i] == '/' || name[i] == '\\' || name[i] == '\0') {
            return false;
        }
    }
    return true;
}

PathCheck checkRelativePath(const std::string &path, bool hasSymlink)
{
    if (path.empty()) {
        return kPathEmpty;
    }
    if (path.size() > kMaxLibraryPathBytes) {
        return kPathTooLong;
    }
    std::string::size_type start = 0;
    while (start <= path.size()) {
        std::string::size_type end = path.find('/', start);
        if (end == std::string::npos) {
            end = path.size();
        }
        const std::string part = path.substr(start, end - start);
        if (part.empty()) {
            return kPathEmpty;
        }
        if (part == ".." || part == ".") {
            return kPathParent;
        }
        if (!isSafePathComponent(part)) {
            return kPathBadComponent;
        }
        start = end + 1;
    }
    return hasSymlink ? kPathSymlink : kPathOk;
}

std::string normalizeFolderPath(const std::string &path)
{
    std::string out = path;
    while (out.size() > 1 && out[out.size() - 1] == '/') {
        out.erase(out.size() - 1);
    }
    return out;
}

VolumeKind volumeKindForPath(const std::string &path, const std::string &internalRoot,
                             const std::string &sdRoot)
{
    if (path.empty() || path[0] != '/' || hasParentComponent(path)) {
        return kVolumeOther;
    }
    const std::string clean = normalizeFolderPath(path);
    // The SD root is tested first: it may be mounted below the internal root's tree.
    if (isUnderRoot(clean, sdRoot)) {
        return kVolumeSd;
    }
    if (isUnderRoot(clean, internalRoot)) {
        return kVolumeInternal;
    }
    return kVolumeOther;
}

const char *volumeKindName(VolumeKind kind)
{
    switch (kind) {
    case kVolumeInternal: return "internal";
    case kVolumeSd: return "sd";
    case kVolumeOther: break;
    }
    return "other";
}

bool sameVolume(const std::string &a, const std::string &b, const std::string &internalRoot,
                const std::string &sdRoot)
{
    const VolumeKind va = volumeKindForPath(a, internalRoot, sdRoot);
    return va != kVolumeOther && va == volumeKindForPath(b, internalRoot, sdRoot);
}

bool foldersOverlap(const std::string &a, const std::string &b)
{
    const std::string na = normalizeFolderPath(a);
    const std::string nb = normalizeFolderPath(b);
    return na == nb || parentOf(na) == nb || parentOf(nb) == na;
}

AddFolderResult checkAddFolder(const std::vector<std::string> &existing, const std::string &path,
                               const std::string &internalRoot, const std::string &sdRoot)
{
    if (existing.size() >= kMaxLibraryFolders) {
        return kAddFolderLimit;
    }
    const std::string clean = normalizeFolderPath(path);
    if (clean.empty() || clean[0] != '/' || clean.size() > kMaxLibraryPathBytes ||
        clean.find("//") != std::string::npos || hasParentComponent(clean) ||
        clean.find('\0') != std::string::npos) {
        return kAddFolderBadPath;
    }
    if (volumeKindForPath(clean, internalRoot, sdRoot) == kVolumeOther) {
        return kAddFolderBadVolume;
    }
    for (std::size_t i = 0; i < existing.size(); ++i) {
        if (foldersOverlap(existing[i], clean)) {
            return kAddFolderOverlaps;
        }
    }
    return kAddFolderOk;
}

AddFileResult checkAddFile(const std::string &path, const std::string &internalRoot,
                           const std::string &sdRoot)
{
    if (path.empty() || path[0] != '/' || path.size() > kMaxLibraryPathBytes ||
        path.find("//") != std::string::npos || hasParentComponent(path) ||
        path.find('\0') != std::string::npos || path[path.size() - 1] == '/') {
        return kAddFileBadPath;
    }
    if (volumeKindForPath(path, internalRoot, sdRoot) == kVolumeOther) {
        return kAddFileBadVolume;
    }
    const std::string::size_type slash = path.rfind('/');
    if (!isSafePathComponent(path.substr(slash + 1))) {
        return kAddFileBadPath;
    }
    return bookFormatForName(path.substr(slash + 1)).empty() ? kAddFileUnsupported : kAddFileOk;
}

ScanEntryAction scanEntryAction(int depth, bool isDirectory, bool isSymlink,
                                const std::string &name)
{
    if (isSymlink || !isSafePathComponent(name) || depth < 0 || depth > kLibraryFolderDepth) {
        return kScanSkip;
    }
    if (isDirectory) {
        return depth < kLibraryFolderDepth ? kScanDescend : kScanSkip;
    }
    return bookFormatForName(name).empty() ? kScanSkip : kScanBook;
}

ScanFileVerdict classifyScannedFile(bool known, unsigned long long storedSize, long long storedMtime,
                                    unsigned long long size, long long mtime)
{
    if (known && storedSize == size && storedMtime == mtime) {
        return kScanUnchanged;
    }
    return kScanRehash;
}

std::string scanRelativePath(const std::string &subfolder, const std::string &name)
{
    if (!isSafePathComponent(name)) {
        return std::string();
    }
    if (subfolder.empty()) {
        return name;
    }
    return isSafePathComponent(subfolder) ? subfolder + "/" + name : std::string();
}

RehashVerdict classifyRehashedSource(const std::string &storedSha256, const std::string &newSha256)
{
    if (storedSha256.size() != newSha256.size()) {
        return kRehashReplaced;
    }
    for (std::string::size_type i = 0; i < storedSha256.size(); ++i) {
        char a = storedSha256[i];
        char b = newSha256[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) {
            return kRehashReplaced;
        }
    }
    return storedSha256.empty() ? kRehashReplaced : kRehashSameContent;
}

HashVerdict classifyHashedFile(bool shaKnown, bool otherSourcePresent, bool sizeMatches)
{
    if (!shaKnown) {
        return kHashNewBook;
    }
    if (otherSourcePresent) {
        return kHashDuplicate;
    }
    return sizeMatches ? kHashRelink : kHashNewBook;
}

int chooseActiveSource(const std::vector<BookSource> &present)
{
    for (std::size_t i = 0; i < present.size(); ++i) {
        if (present[i].volume == kVolumeInternal) {
            return static_cast<int>(i);
        }
    }
    return present.empty() ? -1 : 0;
}

BookLimitResult checkBookLimit(std::size_t current, std::size_t found)
{
    BookLimitResult result;
    const std::size_t room = current >= kMaxLibraryBooks ? 0 : kMaxLibraryBooks - current;
    result.accepted = found < room ? found : room;
    result.exceeded = found > room;
    return result;
}

} // namespace core
} // namespace berryreader

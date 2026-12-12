#ifndef BERRYREADER_CORE_LIBRARYPATHS_H
#define BERRYREADER_CORE_LIBRARYPATHS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Rules for library folders and book sources. A folder source is the chosen
// folder plus ONE level of subfolders; limits are 16 folders and 5,000 books; a book's identity is
// its SHA-256; a duplicate keeps one book with the internal-storage copy active. Pure decisions:
// listing, stat and hashing are done by the platform.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Most library folders. */
const std::size_t kMaxLibraryFolders = 16;
/** Most books in the library. */
const std::size_t kMaxLibraryBooks = 5000;
/** Subfolder levels read below a library folder: ONE. */
const int kLibraryFolderDepth = 1;
/** Longest path (bytes) and path component accepted. */
const std::size_t kMaxLibraryPathBytes = 1024;
const std::size_t kMaxPathComponentBytes = 255;

/** True for a name that may be one path component: not empty, not "." or "..", no separator or NUL. */
bool isSafePathComponent(const std::string &name);

/** Why a relative path is refused. */
enum PathCheck {
    kPathOk,
    kPathEmpty,          ///< No path, or an empty component ("a//b", leading or trailing '/').
    kPathParent,         ///< A ".." (or ".") component.
    kPathBadComponent,   ///< A component with a backslash or NUL, or over the length limit.
    kPathTooLong,
    kPathSymlink         ///< The platform saw a symlink in the path.
};

/**
 * Checks a '/'-separated relative path (below a library folder or a BBIF folder).
 * `hasSymlink` is the platform's lstat result for any component: a symlink is never followed.
 */
PathCheck checkRelativePath(const std::string &path, bool hasSymlink);

/** Where a path lives. */
enum VolumeKind {
    kVolumeInternal,   ///< Device (internal shared) storage.
    kVolumeSd,         ///< SD card.
    kVolumeOther       ///< Neither: not allowed as a library location.
};

/**
 * The volume of an absolute path, by root: `internalRoot` and `sdRoot` are the mount paths the
 * platform resolved (an empty root matches nothing). A path matches a root only at a component
 * boundary and never when it contains a ".." component.
 */
VolumeKind volumeKindForPath(const std::string &path, const std::string &internalRoot,
                             const std::string &sdRoot);

/** Stable text of a volume kind as stored in `library_folders` / `book_sources`: "internal", "sd", "other". */
const char *volumeKindName(VolumeKind kind);

/** True when both paths are on the same, known volume (needed for an atomic rename). */
bool sameVolume(const std::string &a, const std::string &b, const std::string &internalRoot,
                const std::string &sdRoot);

/** Path without trailing '/' (a lone "/" stays); the platform compares folders in this form. */
std::string normalizeFolderPath(const std::string &path);

/** True when `a` and `b` are the same folder, or one is a direct subfolder of the other. */
bool foldersOverlap(const std::string &a, const std::string &b);

/** Why adding a folder is refused. */
enum AddFolderResult {
    kAddFolderOk,
    kAddFolderLimit,          ///< Already 16 folders.
    kAddFolderBadPath,        ///< Not absolute, has "..", empty components or is too long.
    kAddFolderBadVolume,      ///< Not inside shared storage or the SD card.
    kAddFolderOverlaps        ///< Same folder as, or one level around, an existing one.
};

/** Rules for adding a library folder. `existing` are the stored folders. */
AddFolderResult checkAddFolder(const std::vector<std::string> &existing, const std::string &path,
                               const std::string &internalRoot, const std::string &sdRoot);

/** Why adding a single book file in place is refused (the "Choose book" action). */
enum AddFileResult {
    kAddFileOk,
    kAddFileBadPath,        ///< Not absolute, has "..", empty components or is too long.
    kAddFileBadVolume,      ///< Not inside shared storage or the SD card.
    kAddFileUnsupported     ///< The name has no supported extension (epub, txt, mobi, prc, azw3).
};

/**
 * Rules for adding one book file in place: an absolute path below shared storage or the SD
 * mount, with a supported extension. The file's folder is NOT added to the library.
 */
AddFileResult checkAddFile(const std::string &path, const std::string &internalRoot,
                           const std::string &sdRoot);

/** What the scanner does with one directory entry. */
enum ScanEntryAction {
    kScanSkip,      ///< Not a book, a symlink, an unsafe name or too deep.
    kScanDescend,   ///< A subfolder to list (only directly below the chosen folder).
    kScanBook       ///< A candidate book file (supported extension).
};

/**
 * `depth` is 0 for entries of the chosen folder and 1 for entries of its subfolders. Symlinks and
 * unsafe names are skipped; directories are listed only at depth 0; files need epub, txt, mobi,
 * prc or azw3 (case-insensitive).
 */
ScanEntryAction scanEntryAction(int depth, bool isDirectory, bool isSymlink,
                                const std::string &name);

/** What the scanner does with a known path after stat. */
enum ScanFileVerdict {
    kScanUnchanged,   ///< Same size and mtime: no read, no hash.
    kScanRehash       ///< New path or size/mtime changed: hash it (governed, off the UI thread).
};

/** The cheap comparison of a listed file with its `book_sources` row (`known` false: new path). */
ScanFileVerdict classifyScannedFile(bool known, unsigned long long storedSize, long long storedMtime,
                                    unsigned long long size, long long mtime);

/**
 * The path stored in `book_sources` for a file found by a scan: "name" directly in the chosen
 * folder, or "subfolder/name" one level below. Empty when either part is not a safe component.
 */
std::string scanRelativePath(const std::string &subfolder, const std::string &name);

/** What a re-hash of a file at a known source path found, compared with the book it belonged to. */
enum RehashVerdict {
    kRehashSameContent,   ///< Same SHA-256: only size/mtime changed, update the source row.
    kRehashReplaced       ///< Different SHA-256: another file now sits at that path.
};

/**
 * `storedSha256` is the hash registered for the book at that path, `newSha256` the one just
 * computed (compared ignoring case). A replaced file is treated as a new or relinked source: the
 * old source row is dropped and the new content goes through classifyHashedFile.
 */
RehashVerdict classifyRehashedSource(const std::string &storedSha256, const std::string &newSha256);

/** What a hashed file turns out to be. */
enum HashVerdict {
    kHashNewBook,      ///< SHA-256 not known: register and queue.
    kHashDuplicate,    ///< Known book that still has another present source: one more source.
    kHashRelink        ///< Known book whose sources vanished and the size matches: relink.
};

/**
 * `shaKnown`: a book with this SHA-256 exists. `otherSourcePresent`: one of its sources still
 * exists. `sizeMatches`: the size equals that book's registered size. A relink needs both the same
 * size and the same SHA-256.
 */
HashVerdict classifyHashedFile(bool shaKnown, bool otherSourcePresent, bool sizeMatches);

/** One path where a book's file is found. */
struct BookSource {
    BookSource() : volume(kVolumeOther) {}
    BookSource(const std::string &p, VolumeKind v) : path(p), volume(v) {}
    std::string path;
    VolumeKind volume;
};

/**
 * Index of the active source among the present copies of one book: the first on internal storage,
 * otherwise the first one (the SD copy is the fallback). -1 for an empty list.
 */
int chooseActiveSource(const std::vector<BookSource> &present);

/** Result of checking a batch of new books against the 5,000 limit. */
struct BookLimitResult {
    BookLimitResult() : accepted(0), exceeded(false) {}
    std::size_t accepted;   ///< How many of the new books fit.
    bool exceeded;          ///< True when some did not fit: the scan must report it, not cut silently.
};

/** How many of `found` new books fit when `current` books exist. */
BookLimitResult checkBookLimit(std::size_t current, std::size_t found);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_DISKQUOTA_H
#define BERRYREADER_CORE_DISKQUOTA_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The L3 (persistent layout cache) quota policy and the path-safety rules
// every cache clean-up is checked against. File access itself lives in src/platform/.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Provisional L3 quota of one book's `library/<id>/cache/layout/` folder: 16 MiB. */
const unsigned long long kLayoutCacheQuotaBytes = 16ULL * 1024ULL * 1024ULL;
/** Largest number of cache files kept per book. */
const std::size_t kLayoutCacheMaxFiles = 64;

/** One file found in a cache folder. */
struct DiskCacheFile {
    DiskCacheFile() : bytes(0), modifiedSecs(0) {}
    DiskCacheFile(const std::string &n, unsigned long long b, long long m)
        : name(n), bytes(b), modifiedSecs(m) {}

    std::string name;
    unsigned long long bytes;
    long long modifiedSecs;  ///< Last modification time (any monotonic unit; only the order matters).
};

/** What to delete to bring a cache folder back inside its quota. */
struct DiskQuotaPlan {
    DiskQuotaPlan() : totalBytes(0), remainingBytes(0), remainingFiles(0) {}

    /** Indexes into the scanned list, oldest file first. */
    std::vector<std::size_t> evict;
    unsigned long long totalBytes;      ///< Bytes before eviction.
    unsigned long long remainingBytes;  ///< Bytes after the planned eviction.
    std::size_t remainingFiles;
};

/**
 * Plans the eviction of the oldest files (by modification time, then by name) until both the
 * byte quota and the file-count cap hold. A file named `keepName` is never evicted (the one
 * just written), so the result can stay over quota when that single file is bigger than it.
 */
DiskQuotaPlan planDiskQuota(const std::vector<DiskCacheFile> &files, unsigned long long quotaBytes,
                            std::size_t maxFiles, const std::string &keepName);

/**
 * True when `relativePath` (relative to the app data directory, `/` separators) is a layout
 * cache folder or something inside it: exactly `library/<bookId>/cache/layout[/...]` with a
 * valid book ID and no empty, `.` or `..` segment, no backslash and no drive or leading slash.
 */
bool isSafeLayoutCachePath(const std::string &relativePath);

/**
 * True for the paths cache clean-up must never touch: `db/`, `fonts/`, `covers/`, and
 * `library/<bookId>/original/` (and anything inside them). Also true for a path that cannot
 * be told apart from those (contains `..`, a backslash, or is absolute), so a doubtful path is
 * refused rather than deleted.
 */
bool isProtectedStoragePath(const std::string &relativePath);

/**
 * True when `name` is a layout cache file name made by layoutCacheFileName(): ends in `.blc`,
 * only letters, digits, `-` and `_` before the suffix, and is at most 160 bytes. Clean-up deletes only
 * such files inside a layout cache folder.
 */
bool isLayoutCacheFileName(const std::string &name);

} // namespace core
} // namespace berryreader

#endif

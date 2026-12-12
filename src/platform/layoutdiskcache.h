#ifndef BERRYREADER_PLATFORM_LAYOUTDISKCACHE_H
#define BERRYREADER_PLATFORM_LAYOUTDISKCACHE_H

#include <QtCore/QString>

#include <vector>

#include "core/cachebudget.h"
#include "core/layoutcodec.h"
#include "storagepaths.h"

/**
 * Persistent L3 layout cache: serialised chunk-window geometry in
 * `library/<bookId>/cache/layout/`, keyed by (generation, centre chunk, layoutConfigKey) with a
 * CRC32 over every file. The cache is only an accelerator: a missing, damaged or foreign file is
 * deleted and the layout is simply computed again.
 *
 * Safety: the cache writes and deletes only `*.blc` files (and their `.part` temp files) in a
 * book's `cache/layout/` folder; every deletion is checked with core::isSafeLayoutCachePath() and
 * core::isProtectedStoragePath(), so `original/`, `db/`, `fonts/` and `covers/` can never be
 * reached. Bounded: per book core::kLayoutCacheQuotaBytes / kLayoutCacheMaxFiles (oldest files
 * go first, the file just written never).
 *
 * Threading: file I/O, so never on the UI thread; the engine's worker thread owns an instance.
 * Book text is never logged.
 */
class LayoutDiskCache
{
public:
    /** Outcome of load(). */
    enum LoadStatus {
        kMiss = 0,  ///< No usable file (absent, other version, other key, or no temp budget).
        kHit,       ///< Blocks decoded from disk.
        kRebuilt    ///< A damaged file was found and deleted: compute the layout again.
    };

    explicit LayoutDiskCache(const StoragePaths &paths);

    /**
     * Reads the cached window for `key`. The file's bytes are charged to `budget`'s temp
     * category while they are decoded (and released before returning); with no room the cache
     * reports a miss instead of reading.
     * @param budget optional temp-memory tracker
     */
    LoadStatus load(const QString &bookId, const berryreader::core::LayoutCacheKey &key,
                    std::vector<berryreader::core::LayoutBlock> *blocks,
                    berryreader::core::CacheBudget *budget = 0) const;

    /**
     * Writes the window (temp file, then one POSIX rename) unless an equal file already exists,
     * then trims the folder to its quota.
     * @return false when the window could not be encoded or written (nothing is left behind)
     */
    bool store(const QString &bookId, const berryreader::core::LayoutCacheKey &key,
               const std::vector<berryreader::core::LayoutBlock> &blocks) const;

    /** Deletes the file of one key (a file that does not describe the blocks it should). */
    bool erase(const QString &bookId, const berryreader::core::LayoutCacheKey &key) const;

    /** Deletes the oldest files of one book until its quota holds; keeps `keepName`. */
    void enforceQuota(const QString &bookId, const QString &keepName) const;

    /** Deletes one book's layout cache folder. @return false when it could not be removed. */
    bool clearBook(const QString &bookId) const;

    /**
     * Deletes the layout cache of every book in the library (the user's "Clear layout cache").
     * Bookmarks, reading positions, `original/`, optimized generations, fonts and covers stay.
     * @param booksCleared optional count of books whose cache folder was removed or absent
     * @return false when any folder could not be removed
     */
    bool clearAll(int *booksCleared = 0) const;

    /** Number of `*.blc` files and their total bytes in one book's cache (diagnostics, self-test). */
    int fileCount(const QString &bookId, qint64 *totalBytes = 0) const;

private:
    /** True when `absolutePath` is inside the layout cache folder of a book under the root. */
    bool isSafeToDelete(const QString &absolutePath) const;

    StoragePaths m_paths;
};

#endif

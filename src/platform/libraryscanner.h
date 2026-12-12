#ifndef BERRYREADER_PLATFORM_LIBRARYSCANNER_H
#define BERRYREADER_PLATFORM_LIBRARYSCANNER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "libraryfolderrepository.h"
#include "scanthrottle.h"
#include "storagepaths.h"

/** Counters of one scan (or of the part done so far). */
struct ScanSummary {
    ScanSummary()
        : foldersScanned(0), foldersUnavailable(0), fileSourcesChecked(0), fileSourcesMissing(0)
        , filesListed(0), filesUnchanged(0), filesHashed(0), booksRegistered(0), failedBooks(0)
        , duplicates(0), relinked(0), updated(0), errors(0), skippedByLimit(0), limitReached(false)
        , cancelled(false), bytesHashed(0), registerMs(0), totalMs(0)
    {
    }

    int foldersScanned;       ///< Folders that were present and listed.
    int foldersUnavailable;   ///< Folders that could not be read (SD card removed): their books are untouched.
    int fileSourcesChecked;   ///< Single-file sources that were present.
    int fileSourcesMissing;   ///< Single-file sources whose file is gone: untouched, shown "not available".
    int filesListed;          ///< Candidate book files seen (supported extension, safe name).
    int filesUnchanged;       ///< Same size and mtime as the stored row: no read, no hash.
    int filesHashed;          ///< New or changed files that were hashed.
    int booksRegistered;      ///< New books (QUEUED, with a job).
    int failedBooks;          ///< New books that cannot be read (FAILED row, no job).
    int duplicates;           ///< Files that became one more source of a known book.
    int relinked;             ///< Files that relinked a book whose source vanished.
    int updated;              ///< Known places whose size/mtime changed but not the content.
    int errors;               ///< Files that could not be registered (unreadable, database error).
    int skippedByLimit;       ///< New files not registered because the book limit was reached.
    bool limitReached;        ///< The 5,000 book limit stopped new registrations: reported, never silent.
    bool cancelled;
    qint64 bytesHashed;
    qint64 registerMs;        ///< Time spent in registrations (hash, light parse, database).
    qint64 totalMs;           ///< Whole scan; totalMs - registerMs is listing and comparing.
};

/** Receives a progress report per batch of files (on the scan thread). */
class IScanSink
{
public:
    virtual ~IScanSink() {}
    /** `sofar` holds the counters up to now; called every few dozen files and at the end of each folder. */
    virtual void scanBatch(const ScanSummary &sofar) = 0;
};

/**
 * Scans the library sources. A folder source is the chosen folder
 * plus ONE level of subfolders; entries are listed and compared with `book_sources` (size and
 * mtime, no file read); only new or changed files are hashed and registered (BookRegistrar). A
 * single-file source is only re-checked. The database is the index: there is no separate cache.
 *
 *  - Symlinks, hidden entries, unsafe names, other extensions and deeper levels are skipped
 *    (core::scanEntryAction); the file system is never followed outside the chosen folder.
 *  - A folder that cannot be read (SD card removed) is reported and left alone: nothing is
 *    deleted and its books simply show "not available" (computed by BookSourceResolver).
 *  - At most core::kMaxLibraryBooks books: when the limit is reached the scan stops adding new
 *    books and says so in the summary.
 *  - Bounded: at most kMaxScanEntries directory entries per folder; the known sources of a folder
 *    are read in batches of 500 and held in memory only for that folder.
 *
 * It does not decide WHEN to run (start, foreground return, manual Refresh): the caller does, on a
 * worker thread, never on the UI thread. Blocking file, hash and SQLite work; the connection must
 * belong to the calling thread, which is the only writer of books during the scan.
 */
class LibraryScanner
{
public:
    /** Most directory entries read from one folder (and from each subfolder). */
    static const int kMaxScanEntries = 20000;
    /** Files between two progress reports. */
    static const int kBatchFiles = 25;

    LibraryScanner(const StoragePaths &paths, const QString &connectionName);

    /** Scans every folder and re-checks every single-file source. */
    ScanSummary scanAll(const QAtomicInt *cancel, IScanThrottle *throttle, IScanSink *sink);

    /** Scans one folder (after it was added). */
    ScanSummary scanFolder(const LibraryFolderRecord &folder, const QAtomicInt *cancel,
                           IScanThrottle *throttle, IScanSink *sink);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

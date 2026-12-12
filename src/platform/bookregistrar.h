#ifndef BERRYREADER_PLATFORM_BOOKREGISTRAR_H
#define BERRYREADER_PLATFORM_BOOKREGISTRAR_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "libraryfolderrepository.h"
#include "scanthrottle.h"
#include "storagepaths.h"

/** One book file found by a scan, or chosen with "Choose book". */
struct RegisterRequest {
    RegisterRequest() : folderId(-1), hasKnownSource(false) {}

    QString absolutePath;     ///< Where the file is now; never copied, never written.
    qint64 folderId;          ///< The library folder row id, or -1 for a single-file source.
    QString storedPath;       ///< `book_sources.path`: relative to the folder, or absolute for a file source.
    QString volumeKind;       ///< "internal" or "sd".
    /** The existing `book_sources` row of this exact place (a file whose size or mtime changed). */
    bool hasKnownSource;
    BookSourceRecord knownSource;
};

/** What BookRegistrar::registerFile did. */
enum RegisterStatus {
    kRegisteredNew,         ///< A new book: row QUEUED, job row, source row, metadata and cover.
    kRegisteredFailedBook,  ///< A new book that cannot be read: row FAILED with the reason, no job.
    kRegisteredDuplicate,   ///< Same SHA-256 as a book with another present copy: one more source.
    kRegisteredRelinked,    ///< Same SHA-256 and size as a book whose copy vanished: the source moved.
    kRegisteredUpdated,     ///< Same content at a known place: size and mtime refreshed.
    kRegisterLimit,         ///< The 5,000 book limit is reached: nothing was added.
    kRegisterCancelled,     ///< Stopped by the cancel flag or the throttle: nothing was added.
    kRegisterError          ///< The file or the database could not be used: see `detail`.
};

/** The result of one registration. */
struct RegisterOutcome {
    RegisterOutcome() : status(kRegisterError), bytes(0), hashMs(-1), parseMs(-1) {}

    RegisterStatus status;
    QString bookId;      ///< The book the file now belongs to (empty for the error, limit and cancel cases).
    QString sha256;      ///< Hex SHA-256 of the file.
    QString detail;      ///< English detail for the log; never book text.
    qint64 bytes;        ///< Bytes hashed (read, not copied).
    qint64 hashMs;
    qint64 parseMs;      ///< Light parse (metadata and cover); -1 when it did not run.
};

/**
 * Registers one book file IN PLACE. Light: format check (extension
 * and signature through the existing parser cores: ZIP central directory, DRM, PalmDB), embedded
 * metadata and cover, SHA-256. No copy of the book, no `content/` (sanitised HTML). The new book is
 * QUEUED with its job row and source row written in ONE transaction, so a kill never leaves a book
 * without its job or a job without its book; the BBIF is built later by the queue.
 *
 * Identity is the SHA-256 (core::classifyHashedFile): the same bytes in two places are one book with
 * two sources (the internal copy is the active one, see BookSourceResolver); a vanished source plus a
 * new place with the same size and SHA-256 is a relink (bookmarks, positions and BBIF are kept); a
 * file replaced at a known place by other content drops the old source row and is registered as a
 * new or relinked source. A book that cannot be parsed (DRM, damaged) becomes a
 * FAILED row with the stable reason code, so the next scan does not retry it.
 *
 * `findSourceByPath` is called before every source insert (no unique index exists on
 * (folder_id, path)).
 *
 * Blocking file, hash and SQLite work: never on the UI thread. The connection must belong to the
 * calling thread, which is also the only thread that writes books during a scan.
 */
class BookRegistrar
{
public:
    BookRegistrar(const StoragePaths &paths, const QString &connectionName);

    /**
     * @param cancel   non-zero requests a stop (may be null)
     * @param throttle paces the hashing (may be null)
     */
    RegisterOutcome registerFile(const RegisterRequest &request, const QAtomicInt *cancel,
                                 IScanThrottle *throttle);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

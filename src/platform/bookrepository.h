#ifndef BERRYREADER_PLATFORM_BOOKREPOSITORY_H
#define BERRYREADER_PLATFORM_BOOKREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>

#include "core/bookstate.h"

/** One row of the `books` table (only the columns the import pipeline needs so far). */
struct BookRecord {
    BookRecord()
        : fileSize(0)
        , state(berryreader::core::kBookQueued)
        , processingProgress(0)
        , contentFormatVersion(0)
        , nativeFormatVersion(0)
        , addedAt(0)
    {
    }

    QString id;               ///< UUID text without braces; stable for the life of the book.
    QString format;           ///< "epub", "txt", "mobi", ...
    QString title;
    QString author;
    QString isbn;             ///< Filled by findById only.
    QString language;         ///< Filled by findById only.
    QString sha256;           ///< Hex SHA-256 of the original file (duplicate detection).
    qint64 fileSize;
    QString originalName;     ///< File name of the source, for display only.
    berryreader::core::BookState state;
    QString stateError;
    int processingProgress;   ///< 0..100
    int contentFormatVersion;
    int nativeFormatVersion;  ///< Schema v2: BBIF format version (0 when not yet prepared).
    QString activeGeneration; ///< Schema v2: active generation ID under <shared>/BBIF/<bookId>/.
    QString coverSource;      ///< "none", "embedded", "openlibrary" or "user"; filled by findById only.
    QString metadataLockedFields;  ///< Comma separated field names edited by hand; filled by findById only.
    qint64 addedAt;           ///< Unix seconds (UTC).
};

/**
 * Schema v3: lowercase hex SHA-256 of the four small files of the active BBIF generation.
 * All empty until a generation is activated. Compared when a book is opened or validated.
 */
struct BookDigests {
    QString manifest;   ///< manifest.json
    QString index;      ///< content.idx
    QString styles;     ///< styles.bin
    QString toc;        ///< toc.json
};

/** The columns of a book that the queue's startup recovery and sweeps need. */
struct BookRef {
    BookRef() : state(berryreader::core::kBookQueued), nativeFormatVersion(0), attemptCount(0) {}

    QString id;
    berryreader::core::BookState state;
    int nativeFormatVersion;
    QString activeGeneration;
    int attemptCount;          ///< `books.attempt_count` (authoritative), never negative.
};

/**
 * Reads and writes `books`. Uses the QtSql connection named at construction, which must
 * belong to the calling thread (see Database). Every call is one statement, hence atomic;
 * a multi-statement import step must wrap its calls in its own transaction.
 */
class BookRepository
{
public:
    explicit BookRepository(const QString &connectionName);

    /** A new random UUID text without braces, for a book about to be inserted. */
    static QString newBookId();

    /**
     * Inserts a book. `record.id` and `record.sha256` must be set; `addedAt` of 0 means
     * "now". Returns false and fills `error` on failure (e.g. a duplicate id).
     */
    bool insertBook(const BookRecord &record, QString *error);

    /**
     * Looks a book up by file hash. A READY or in-progress row is preferred over a FAILED
     * one, so a failed import never hides a good copy.
     *
     * @param found  set to whether a row exists
     * @param record filled when found
     * @return false only when the query itself failed (then `error` says why)
     */
    bool findBySha256(const QString &sha256, bool *found, BookRecord *record, QString *error);

    /**
     * Reads one book by id, with every column of BookRecord (the rebuild needs the locked
     * fields and the cover source).
     *
     * @param found  set to whether the row exists
     * @return false only when the query itself failed (then `error` says why)
     */
    bool findById(const QString &id, bool *found, BookRecord *record, QString *error);

    /**
     * Sets the processing state of one book. `stateError` is stored as given (empty clears
     * it); `progress` is clamped to 0..100. Returns false when the book does not exist.
     */
    bool updateState(const QString &id, berryreader::core::BookState state,
                     const QString &stateError, int progress, QString *error);

    /**
     * Deletes one book row (child rows go with it through ON DELETE CASCADE). The importer
     * uses it to undo its own insert when the move into the library fails, so no orphan row
     * is left. Files are not touched. Returns false when the book does not exist.
     */
    bool deleteBook(const QString &id, QString *error);

    /**
     * Stores the four fields a user edited by hand with the new
     * `metadata_locked_fields` list, and sets `metadata_state` EDITED and `metadata_source` "user".
     * Allowed in every book state, QUEUED and PROCESSING included; refused (false)
     * only when the book does not exist.
     */
    bool updateEditedDetails(const QString &id, const QString &title, const QString &author,
                             const QString &isbn, const QString &language,
                             const QString &lockedFields, QString *error);

    /**
     * Stores the fields a user confirmed from an Open Library candidate with
     * the new `metadata_locked_fields` list, and sets `metadata_state` FETCHED and
     * `metadata_source` "openlibrary". Same rule as updateEditedDetails (every state is allowed).
     */
    bool updateFetchedDetails(const QString &id, const QString &title, const QString &author,
                              const QString &isbn, const QString &language,
                              const QString &lockedFields, QString *error);

    /**
     * Sets `cover_source` ("none", "embedded", "openlibrary" or "user"). Allowed in every book
     * state; refused (false) only when the book does not exist.
     */
    bool updateCoverSource(const QString &id, const QString &coverSource, QString *error);

    /**
     * Updates Schema v2 BBIF tracking columns (`native_format_version`, `active_generation`).
     * Passing version 0 and empty generation invalidates the active BBIF generation.
     */
    bool updateNativeGeneration(const QString &id, int nativeFormatVersion,
                                const QString &activeGeneration, QString *error);

    /**
     * Schema v3: stores the digests of the active generation. The queue's activation transaction
     * calls it together with updateNativeGeneration and the state change. Returns false
     * when the book does not exist.
     */
    bool updateDigests(const QString &id, const BookDigests &digests, QString *error);

    /**
     * Schema v3: reads the stored digests. `found` tells whether the book exists; false only when
     * the query failed.
     */
    bool findDigests(const QString &id, bool *found, BookDigests *digests, QString *error);

    /**
     * Schema v3: stores the build attempt count and the stable error code of the last failure
     * (empty clears it). A manual Retry passes 0. Returns false when the book does not exist.
     */
    bool updateAttempts(const QString &id, int attemptCount, const QString &errorCode,
                        QString *error);

    /**
     * Schema v3: reads the build attempt count and the stable error code. `found` tells whether the
     * book exists; false only when the query failed.
     */
    bool findAttempts(const QString &id, bool *found, int *attemptCount, QString *errorCode,
                      QString *error);

    /**
     * Reads the id, state, BBIF version, active generation and attempt count of every book (at most
     * `limit`, ordered by id). The library is bounded by 5,000 books, so the caller passes a bound a
     * little above that. Used by the startup recovery and the sweeps.
     */
    bool listBookRefs(int limit, QList<BookRef> *refs, QString *error);

    /** Number of book rows (the 5,000 book limit check), or -1 when the query failed. */
    int countBooks(QString *error);

private:
    QString m_connection;
};

#endif

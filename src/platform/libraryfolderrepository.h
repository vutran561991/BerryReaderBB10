#ifndef BERRYREADER_PLATFORM_LIBRARYFOLDERREPOSITORY_H
#define BERRYREADER_PLATFORM_LIBRARYFOLDERREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

/** One row of `library_folders` (schema v3). */
struct LibraryFolderRecord {
    LibraryFolderRecord() : folderId(0), addedAt(0), lastScanAt(0) {}

    qint64 folderId;       ///< Row id; 0 for a row not yet inserted.
    QString path;          ///< Absolute folder path, no trailing '/'.
    QString volumeLabel;   ///< Display label of the volume; may be empty.
    QString volumeKind;    ///< "internal" or "sd".
    qint64 addedAt;        ///< Unix seconds (UTC); 0 on insert means "now".
    qint64 lastScanAt;     ///< Unix seconds (UTC); 0 when never scanned.
    QString state;         ///< "ACTIVE" on insert; free text for later use.
};

/**
 * One row of `book_sources` (schema v3): one place where a book's file lives. A book has one row per
 * copy (the same SHA-256 in two places gives two rows, one book). `kind` "folder" has a folder id and
 * a path relative to that folder; `kind` "file" has no folder and an absolute path.
 */
struct BookSourceRecord {
    BookSourceRecord() : sourceId(0), folderId(-1), size(0), mtime(0), lastSeenAt(0) {}

    qint64 sourceId;       ///< Row id; 0 for a row not yet inserted.
    QString bookId;
    QString kind;          ///< "folder" or "file".
    qint64 folderId;       ///< Folder row id, or -1 for kind "file".
    QString path;
    qint64 size;           ///< Bytes at the last scan.
    qint64 mtime;          ///< Unix seconds (UTC) at the last scan.
    QString sha256;        ///< Hex SHA-256 of the file at the last hash.
    QString volumeKind;    ///< "internal" or "sd".
    qint64 lastSeenAt;     ///< Unix seconds (UTC) of the last scan that found the file.
};

/**
 * Reads and writes `library_folders` and `book_sources`: the scan index (the database is the index).
 * Uses the QtSql connection named at construction, which must belong to the
 * calling thread (see Database). Every call is one statement, hence atomic. Limits (16 folders,
 * 5,000 books) and the path rules are decided by core/librarypaths before these calls.
 */
class LibraryFolderRepository
{
public:
    explicit LibraryFolderRepository(const QString &connectionName);

    /** Inserts a folder; `folderId` (may be null) receives the row id. Fails for a duplicate path. */
    bool insertFolder(const LibraryFolderRecord &record, qint64 *folderId, QString *error);
    /** Reads every folder in the order they were added (at most 16 by the library limit). */
    bool listFolders(QList<LibraryFolderRecord> *rows, QString *error);
    /** Number of folders, or -1 when the query failed. */
    int countFolders(QString *error);
    /** Sets `last_scan_at`. Returns false when the folder does not exist. */
    bool setLastScan(qint64 folderId, qint64 scanAt, QString *error);
    /**
     * Deletes a folder; its `book_sources` rows go with it (ON DELETE CASCADE). Books are not
     * deleted here: the caller removes the books returned by booksOnlyInFolder (before this call).
     */
    bool deleteFolder(qint64 folderId, QString *error);

    /** Inserts a source row; `sourceId` (may be null) receives the row id. */
    bool insertSource(const BookSourceRecord &record, qint64 *sourceId, QString *error);
    /** Reads every source of one book (a book has few: one per copy). */
    bool listSourcesForBook(const QString &bookId, QList<BookSourceRecord> *rows, QString *error);
    /**
     * Reads up to `limit` sources of one folder in id order, starting after `afterSourceId`
     * (0 for the first batch): the scanner reads a folder in bounded batches.
     */
    bool listSourcesForFolder(qint64 folderId, qint64 afterSourceId, int limit,
                              QList<BookSourceRecord> *rows, QString *error);
    /**
     * Reads up to `limit` single-file sources (kind "file", no folder) in id order, starting after
     * `afterSourceId` (0 for the first batch): the scanner re-checks them in bounded batches.
     */
    bool listFileSources(qint64 afterSourceId, int limit, QList<BookSourceRecord> *rows,
                         QString *error);
    /**
     * Finds a source by its place: `folderId` -1 and an absolute path for kind "file", otherwise the
     * folder and the relative path. `found` tells whether it exists; false only when the query failed.
     */
    bool findSourceByPath(qint64 folderId, const QString &path, bool *found, BookSourceRecord *row,
                          QString *error);
    /** Sources whose file hash is `sha256` (duplicates and relink candidates). */
    bool listSourcesBySha256(const QString &sha256, QList<BookSourceRecord> *rows, QString *error);
    /** Stores a new size, mtime, hash and last-seen time after a scan. Returns false for no such source. */
    bool updateSourceScan(qint64 sourceId, qint64 size, qint64 mtime, const QString &sha256,
                          qint64 lastSeenAt, QString *error);
    /** Moves a source to another place of the same book (relink after a rename or move). */
    bool updateSourcePath(qint64 sourceId, qint64 folderId, const QString &path, QString *error);
    /** Deletes one source row; the book stays. */
    bool deleteSource(qint64 sourceId, QString *error);
    /** Number of source rows, or -1 when the query failed. */
    int countSources(QString *error);

    /**
     * Ids of the books whose every source is in `folderId` (they leave the library when the folder
     * is removed). A book with a source in another folder, or a single-file source, is not listed.
     */
    bool booksOnlyInFolder(qint64 folderId, QStringList *bookIds, QString *error);

private:
    QString m_connection;
};

#endif

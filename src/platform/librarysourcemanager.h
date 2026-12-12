#ifndef BERRYREADER_PLATFORM_LIBRARYSOURCEMANAGER_H
#define BERRYREADER_PLATFORM_LIBRARYSOURCEMANAGER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "bookregistrar.h"
#include "libraryvolumes.h"
#include "scanthrottle.h"
#include "storagepaths.h"

/** Why adding a source ended as it did. */
enum AddSourceStatus {
    kSourceAdded,         ///< Folder row inserted, or the book registered.
    kSourceAlreadyKnown,  ///< The same single file is already a source (nothing changed).
    kSourceLimit,         ///< 16 folders, or 5,000 books, reached.
    kSourceBadPath,       ///< Not absolute, not an existing readable folder/file, odd components.
    kSourceBadVolume,     ///< Not in shared storage or on the SD card.
    kSourceOverlaps,      ///< The same folder as, or one level around, a stored one.
    kSourceUnsupported,   ///< A file without a supported extension.
    kSourceCancelled,
    kSourceError          ///< A database or file error: see `detail`.
};

/** Result of LibrarySourceManager::addFolder. */
struct AddFolderOutcome {
    AddFolderOutcome() : status(kSourceError), folderId(0) {}
    AddSourceStatus status;
    qint64 folderId;       ///< The new row id (kSourceAdded).
    QString path;          ///< The stored (resolved) path.
    QString detail;
};

/** Result of LibrarySourceManager::addBookFile. */
struct AddBookOutcome {
    AddBookOutcome() : status(kSourceError) {}
    AddSourceStatus status;
    RegisterOutcome registration;   ///< What the registrar did (kSourceAdded and kSourceError).
    QString path;                   ///< The stored (resolved) path.
    QString detail;
};

/**
 * The backend of "Import": add a library folder, add one book file in place, remove
 * a folder. Nothing here copies, moves or writes a book file.
 *
 *  - addFolder: the path is resolved (QFileInfo::canonicalFilePath) and must be an existing readable
 *    folder in shared storage or on the SD card (core::checkAddFolder through LibraryVolumes: 16
 *    folders, no overlap with a stored folder). Only the `library_folders` row is written; the
 *    caller then runs LibraryScanner::scanFolder on a worker thread.
 *  - addBookFile ("Choose book"): the file is registered in place as a `file` source; its folder is
 *    NOT added to the library.
 *  - removeFolder: after the caller's confirmation, the books whose only sources are in that folder
 *    are removed (BBIF, covers, bookmarks, positions, database rows; LibraryWorker::removeBook),
 *    then the folder row and its source rows. The book files are untouched. A book that also has a
 *    source elsewhere keeps that source and stays.
 *
 * Blocking file and SQLite work: never on the UI thread. The connection must belong to the calling
 * thread.
 */
class LibrarySourceManager
{
public:
    LibrarySourceManager(const StoragePaths &paths, const QString &connectionName,
                         const LibraryVolumes &volumes);

    AddFolderOutcome addFolder(const QString &path);

    AddBookOutcome addBookFile(const QString &path, const QAtomicInt *cancel,
                               IScanThrottle *throttle);

    /** @param removedBooks optional: receives the ids of the books that left the library */
    bool removeFolder(qint64 folderId, QStringList *removedBooks, QString *error);

private:
    StoragePaths m_paths;
    QString m_connection;
    LibraryVolumes m_volumes;
};

#endif

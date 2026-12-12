#ifndef BERRYREADER_DEVTOOLS_SELFTESTFIXTURE_H
#define BERRYREADER_DEVTOOLS_SELFTESTFIXTURE_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/importpolicy.h"
#include "platform/storagepaths.h"

/** What FixtureImporter::run did. */
struct ImportOutcome {
    ImportOutcome()
        : status(berryreader::core::kImportFailed)
        , error(berryreader::core::kImportErrorNone)
        , bytes(0)
        , parseMs(-1)
    {
    }

    /** kImportDone (READY), kImportDuplicate, kImportCancelled or kImportFailed. */
    berryreader::core::ImportStatus status;
    berryreader::core::ImportError error;  ///< Set when status is kImportFailed.
    QString bookId;    ///< The book (also for a FAILED row); empty for a duplicate, a cancel or an error.
    QString detail;    ///< English technical detail for the log.
    qint64 bytes;      ///< Bytes hashed by the registrar.
    qint64 parseMs;    ///< The registrar's light parse.
};

/**
 * Developer self-tests only (BR_DEVTOOLS). Puts one book file into a scratch library the way the
 * app does, so the tests need no copy-import: the file is registered IN PLACE (LibrarySourceManager::
 * addBookFile, the "Choose book" path) and, when the book is QUEUED, the real queue engine builds
 * it (QueueEngine, the one builder of the app) until it is READY with an active BBIF generation,
 * or FAILED. The scratch root itself is the only internal library volume, so any file below it is
 * accepted as a source.
 *
 * Blocking work: never on the UI thread. The connection must be open and belong to the calling
 * thread.
 */
class FixtureImporter
{
public:
    FixtureImporter(const StoragePaths &paths, const QString &connectionName);

    /**
     * Registers `sourcePath` and runs the queue for it.
     * @param cancel non-zero stops the registration (the book is then not added)
     */
    ImportOutcome run(const QString &sourcePath, const QAtomicInt *cancel = 0);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

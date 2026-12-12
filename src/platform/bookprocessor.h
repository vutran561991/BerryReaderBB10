#ifndef BERRYREADER_PLATFORM_BOOKPROCESSOR_H
#define BERRYREADER_PLATFORM_BOOKPROCESSOR_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/importpolicy.h"
#include "storagepaths.h"

/** What BookProcessor::resetDetails did. Times are -1 when the stage did not run. */
struct BookProcessOutcome {
    BookProcessOutcome()
        : status(berryreader::core::kImportDone)
        , error(berryreader::core::kImportErrorNone)
        , parsed(false)
        , extractMs(-1)
        , parseMs(-1)
    {
    }

    /** kImportDone, kImportCancelled or kImportFailed. */
    berryreader::core::ImportStatus status;
    berryreader::core::ImportError error;  ///< Set when status is kImportFailed.
    bool parsed;             ///< The book is READY in the database.
    QString detail;          ///< English technical detail for the log (never shown as is).
    qint64 extractMs;
    qint64 parseMs;
};

/**
 * Re-reads a registered book's own details. The old
 * copy-import step `process()` (parse, sanitised `content/`, READY) is gone: the registrar adds
 * books lightly and the queue is the only builder of the readable text.
 *
 * Blocking work: never on the UI thread. The database connection named at construction
 * must be open and belong to the calling thread.
 */
class BookProcessor
{
public:
    BookProcessor(const StoragePaths &paths, const QString &connectionName);

    /**
     * "Reset to the book's own details": parses the book's file
     * lightly (metadata and cover, no content, no BBIF) and stores every parsed field again,
     * clears `metadata_locked_fields`, sets `metadata_state` NONE and replaces a user or Open
     * Library cover by the embedded one (or removes it when the book has none). The book state, its
     * generation and the reading position are not touched. This is NOT a rebuild: a rebuild is
     * "enqueue" (QueueOps::rebuild) and the queue is the only builder.
     *
     * Refused without touching anything: unknown book (kImportErrorNoSuchBook), no available file
     * (kImportErrorNoOriginal), a format without a parser (kImportErrorUnsupportedFormat). A cancel
     * changes nothing.
     *
     * Blocking work: never on the UI thread. The connection must belong to the calling thread.
     */
    BookProcessOutcome resetDetails(const QString &bookId, const QAtomicInt *cancel);

private:
    StoragePaths m_paths;
    QString m_connection;
};

#endif

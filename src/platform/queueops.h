#ifndef BERRYREADER_PLATFORM_QUEUEOPS_H
#define BERRYREADER_PLATFORM_QUEUEOPS_H

#include <QtCore/QString>

#include "storagepaths.h"

/** How a queue operation ended. */
enum QueueOpResult {
    kQueueOpOk,          ///< The book was put in the queue.
    kQueueOpNoBook,      ///< No such book.
    kQueueOpOpenBook,    ///< The reader has the book open: refused (a rebuild never touches the open book).
    kQueueOpNotAllowed,  ///< The book's state does not allow it (rebuild: not READY; retry: not FAILED).
    kQueueOpError        ///< A database error: see `error`.
};

/**
 * The user's "Rebuild" and "Retry". Both only ENQUEUE: they write a QUEUED
 * state and a job row through BbifIntegrity::queueRebuild, with the attempt count reset, and the
 * queue worker does the work. A rebuild keeps the active generation until the new one is activated.
 * Blocking SQLite work: never on the UI thread; the connection must belong to the calling thread.
 */
class QueueOps
{
public:
    QueueOps(const StoragePaths &paths, const QString &connectionName);

    /** Rebuild: READY books only, never the open book. */
    QueueOpResult rebuild(const QString &bookId, QString *error);

    /** Retry: FAILED books only. A manual retry resets the attempt count. */
    QueueOpResult retry(const QString &bookId, QString *error);

private:
    QueueOpResult enqueue(const QString &bookId, bool wantFailed, QString *error);

    StoragePaths m_paths;
    QString m_connection;
};

#endif

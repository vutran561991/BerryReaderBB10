#include "queueops.h"

#include "bbifintegrity.h"
#include "bookactivity.h"
#include "bookrepository.h"
#include "core/bookstate.h"

using namespace berryreader::core;

QueueOps::QueueOps(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

QueueOpResult QueueOps::rebuild(const QString &bookId, QString *error)
{
    return enqueue(bookId, false, error);
}

QueueOpResult QueueOps::retry(const QString &bookId, QString *error)
{
    return enqueue(bookId, true, error);
}

QueueOpResult QueueOps::enqueue(const QString &bookId, bool wantFailed, QString *error)
{
    BookRecord record;
    bool found = false;
    if (!BookRepository(m_connection).findById(bookId, &found, &record, error)) {
        return kQueueOpError;
    }
    if (!found) {
        return kQueueOpNoBook;
    }
    if (!wantFailed && OpenBookRegistry::instance().isOpen(bookId)) {
        return kQueueOpOpenBook;
    }
    if (record.state != (wantFailed ? kBookFailed : kBookReady)) {
        return kQueueOpNotAllowed;
    }
    return BbifIntegrity(m_paths, m_connection).queueRebuild(bookId, QString(), error, true)
               ? kQueueOpOk : kQueueOpError;
}

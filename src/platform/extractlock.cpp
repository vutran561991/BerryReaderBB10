#include "extractlock.h"

#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QSet>
#include <QtCore/QWaitCondition>

namespace {

/** The ids whose folder is in use; as large as the number of threads that unpack at once. */
struct LockState {
    QMutex mutex;
    QWaitCondition released;
    QSet<QString> busy;
};

LockState &state()
{
    static LockState instance;
    return instance;
}

} // namespace

ExtractFolderLock::ExtractFolderLock(const QString &bookId, const QAtomicInt *cancel)
    : m_bookId(bookId)
    , m_locked(false)
    , m_cancelled(false)
{
    LockState &s = state();
    QElapsedTimer waited;
    waited.start();
    QMutexLocker guard(&s.mutex);
    bool announced = false;
    while (s.busy.contains(m_bookId)) {
        if (cancel && int(*cancel) != 0) {
            m_cancelled = true;
            return;
        }
        if (waited.elapsed() >= kMaxWaitMs) {
            qWarning() << "[extract] gave up waiting for the folder of a book in use, ms" << waited.elapsed();
            return;
        }
        if (!announced) {
            announced = true;
            qDebug() << "[extract] folder of this book is in use, waiting";
        }
        s.released.wait(&s.mutex, kWaitSliceMs);
    }
    s.busy.insert(m_bookId);
    m_locked = true;
}

ExtractFolderLock::~ExtractFolderLock()
{
    if (!m_locked) {
        return;
    }
    LockState &s = state();
    QMutexLocker guard(&s.mutex);
    s.busy.remove(m_bookId);
    s.released.wakeAll();
}

bool ExtractFolderLock::locked() const
{
    return m_locked;
}

bool ExtractFolderLock::cancelled() const
{
    return m_cancelled;
}

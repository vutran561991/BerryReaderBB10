#ifndef BERRYREADER_PLATFORM_EXTRACTLOCK_H
#define BERRYREADER_PLATFORM_EXTRACTLOCK_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

/**
 * Keeps two users of one book's extract folder (StoragePaths::extractDirectory) apart.
 *
 * The users are the EPUB and MOBI parsers (EpubParser and MobiParser, called by BookRegistrar when a
 * file is registered and by BookProcessor) and the queue's BBIF builder (BbifBuilder). Each of them
 * empties that folder before it unpacks into it and reads it afterwards, so two of them working on
 * the same book would delete each other's files. A lock is held for the whole use of the folder
 * (unpack, read, remove) and is per book id: other books are never held up.
 *
 * Rules: one lock per thread at a time (no nesting; a second lock of the same book on the same
 * thread would wait until it times out), held only on worker threads, and never while holding any
 * other lock. The wait is bounded (kMaxWaitMs) and checks the cancel flag every kWaitSliceMs.
 */
class ExtractFolderLock
{
public:
    /** Longest time a second user waits for the first one. */
    static const int kMaxWaitMs = 120000;
    /** How often a waiting user looks at its cancel flag. */
    static const int kWaitSliceMs = 200;

    /**
     * Takes the lock of `bookId`, waiting while another user holds it.
     * @param cancel non-zero stops the wait (may be null)
     */
    ExtractFolderLock(const QString &bookId, const QAtomicInt *cancel);
    /** Releases the lock if it was taken. */
    ~ExtractFolderLock();

    /** True when the folder is now this user's; false after a timeout or a cancel. */
    bool locked() const;
    /** True when the wait ended because of the cancel flag (false: it timed out or it is locked). */
    bool cancelled() const;

private:
    Q_DISABLE_COPY(ExtractFolderLock)

    QString m_bookId;
    bool m_locked;
    bool m_cancelled;
};

#endif

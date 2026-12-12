#ifndef BERRYREADER_PLATFORM_BOOKACTIVITY_H
#define BERRYREADER_PLATFORM_BOOKACTIVITY_H

#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QWaitCondition>

class BbifPauseSink;

/**
 * The book the reader has open (replaces a generation lease). Set and cleared by
 * ReadingSession; read by the queue (no rebuild, no generation sweep for that book) and by the delete
 * and folder-removal flows (the open book is never deleted). One book at a time. Thread-safe; one
 * process-wide instance.
 */
class OpenBookRegistry
{
public:
    /** The process-wide registry. */
    static OpenBookRegistry &instance();

    /** Marks `bookId` as the open book (an empty id clears it). */
    void set(const QString &bookId);
    /** Clears the open book. */
    void clear();
    /** The open book's id, or empty. */
    QString current() const;
    /** True when `bookId` is the open book. */
    bool isOpen(const QString &bookId) const;

private:
    OpenBookRegistry();
    OpenBookRegistry(const OpenBookRegistry &);
    OpenBookRegistry &operator=(const OpenBookRegistry &);

    mutable QMutex m_mutex;
    QString m_bookId;
};

/** Why the running job was asked to stop. */
enum JobStopReason {
    kJobStopNone,       ///< Not asked to stop.
    kJobStopDelete,     ///< The book is being deleted: the job's result is dropped.
    kJobStopShutdown    ///< The app is closing: the job goes back to the queue, no attempt counted.
};

/**
 * The job the queue worker is running, published so that another thread can stop it:
 * the delete flow calls stopAndWait() before it removes anything of that book. The worker calls
 * begin() before the build and end() after it. Thread-safe; one process-wide instance.
 */
class ActiveJobRegistry
{
public:
    /** The process-wide registry. */
    static ActiveJobRegistry &instance();

    /** Publishes the job of `bookId` and the sink that can cancel it. */
    void begin(const QString &bookId, BbifPauseSink *sink);
    /** The job ended (any outcome). Wakes the threads waiting in stopAndWait(). */
    void end();
    /** True while the worker runs a job for `bookId`. */
    bool isRunning(const QString &bookId) const;
    /** The reason set by the last stop request of the running job (kJobStopNone when none). */
    JobStopReason stopReason() const;
    /**
     * Cancels the running job when it is the job of `bookId` and waits until it ended.
     * @param timeoutMs longest wait
     * @return true when no job of `bookId` runs any more
     */
    bool stopAndWait(const QString &bookId, JobStopReason reason, int timeoutMs);
    /** Cancels the running job (whatever the book) without waiting: the app is closing. */
    void stopAny(JobStopReason reason);

private:
    ActiveJobRegistry();
    ActiveJobRegistry(const ActiveJobRegistry &);
    ActiveJobRegistry &operator=(const ActiveJobRegistry &);

    mutable QMutex m_mutex;
    QWaitCondition m_ended;
    QString m_bookId;
    BbifPauseSink *m_sink;
    JobStopReason m_reason;
};

#endif

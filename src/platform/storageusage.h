#ifndef BERRYREADER_PLATFORM_STORAGEUSAGE_H
#define BERRYREADER_PLATFORM_STORAGEUSAGE_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantMap>

#include "storagepaths.h"

/**
 * The part of StorageUsage that runs on its own QThread: a bounded, read-only walk over the
 * app's data folders that adds up file sizes. It never deletes, opens or parses a file, follows
 * no symbolic link and stops after kMaxEntries directory entries (the result is then marked
 * truncated). Results are numbers only.
 */
class StorageUsageWorker : public QObject
{
    Q_OBJECT

public:
    /** Upper bound of directory entries visited in one computation. */
    static const int kMaxEntries = 200000;

    explicit StorageUsageWorker(const QString &storageRoot);

    /**
     * Sums the sizes (bytes) of: `content` (<shared>/BBIF/<id>), no books (they stay in the user's folders),
     * `layoutCache` (library/<id>/cache/layout), `covers` and `fonts`. Keys hold qulonglong;
     * `truncated` is a bool. Pure file work, also called directly by the self-test.
     */
    static QVariantMap measure(const StoragePaths &paths);

public Q_SLOTS:
    /** Runs measure() and answers with computed(token, result). */
    void compute(int token);

Q_SIGNALS:
    void computed(int token, const QVariantMap &result);

private:
    StoragePaths m_paths;
};

/**
 * Read-only sizes for the Storage page: Reading content, Layout cache,
 * Covers and Fonts, as translated numbers ("1.8 MB"). The walk runs on a worker thread that is
 * started by the first refresh() and stopped in the destructor; one computation at a time (a
 * refresh while busy is ignored). There is no delete here: clearing the layout cache is the
 * existing readerViewport.clearLayoutCache() (it never touches originals, the database, fonts or
 * covers).
 *
 * QML context object `storageUsage`: refresh() and the properties below.
 */
class StorageUsage : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    /** True once a computation finished. */
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    /** True when the walk hit its entry limit: the sizes are lower bounds. */
    Q_PROPERTY(bool truncated READ truncated NOTIFY stateChanged)
    Q_PROPERTY(QString contentText READ contentText NOTIFY stateChanged)
    Q_PROPERTY(QString layoutCacheText READ layoutCacheText NOTIFY stateChanged)
    Q_PROPERTY(QString coversText READ coversText NOTIFY stateChanged)
    Q_PROPERTY(QString fontsText READ fontsText NOTIFY stateChanged)

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit StorageUsage(const QString &storageRoot, QObject *parent = 0);
    /** Stops the worker thread (waits for it). */
    ~StorageUsage();

    bool busy() const;
    bool ready() const;
    bool truncated() const;
    QString contentText() const;
    QString layoutCacheText() const;
    QString coversText() const;
    QString fontsText() const;

    /** Measures again on the worker; the properties change when the answer arrives. */
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void stateChanged();

private Q_SLOTS:
    void onComputed(int token, const QVariantMap &result);

private:
    Q_DISABLE_COPY(StorageUsage)

    static QString sizeText(qulonglong bytes);

    QThread m_thread;
    StorageUsageWorker *m_worker;
    bool m_started;
    bool m_busy;
    bool m_ready;
    bool m_truncated;
    int m_token;
    QString m_content;
    QString m_layoutCache;
    QString m_covers;
    QString m_fonts;
};

#endif

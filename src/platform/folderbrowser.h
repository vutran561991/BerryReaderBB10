#ifndef BERRYREADER_PLATFORM_FOLDERBROWSER_H
#define BERRYREADER_PLATFORM_FOLDERBROWSER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantMap>

#include "libraryvolumes.h"

/**
 * The listing part of the in-app folder browser ("Choose folder"), on its own
 * thread: it only lists sub-folders. Navigation is limited to shared (device) storage and the SD
 * card, decided by LibraryVolumes (core::volumeKindForPath), so the browser can never leave them.
 * Symlinks and hidden entries are skipped and the list is bounded.
 */
class FolderBrowserWorker : public QObject
{
    Q_OBJECT

public:
    /** Most sub-folders listed in one folder; the rest is reported as `truncated`. */
    static const int kMaxEntries = 500;

    FolderBrowserWorker();

    /**
     * Lists `path` ("" = the storage roots). Pure file work (also called by tests).
     * Result keys: ok, path (resolved, "" for the roots), parent ("" = go to the roots),
     * selectable (a folder that may be added), entries (list of maps name, path), books (supported
     * book files directly in the folder), truncated, sdPresent (roots view only).
     */
    QVariantMap list(const QString &path) const;

public Q_SLOTS:
    /** Lists `path` and answers with listed(), echoing `requestId`. */
    void listFolder(const QString &path, int requestId);

Q_SIGNALS:
    void listed(int requestId, const QVariantMap &result);

private:
    LibraryVolumes m_volumes;
};

/**
 * QML context object `folderBrowser`: open(path) asks for the folders of `path` ("" = storage
 * roots); `listed(result)` answers (keys of FolderBrowserWorker::list). Only the latest request is
 * answered; the worker thread starts at the first open and is stopped by the destructor. Choosing a
 * folder is done by the caller with libraryQueue.addFolder(path), which validates the path again.
 */
class FolderBrowser : public QObject
{
    Q_OBJECT
    /** True while a listing is on its way. */
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

public:
    explicit FolderBrowser(QObject *parent = 0);
    ~FolderBrowser();

    bool busy() const;

    /** Lists the sub-folders of `path` on the worker; an empty path lists the storage roots. */
    Q_INVOKABLE void open(const QString &path);

Q_SIGNALS:
    void busyChanged();
    /** The latest answer: see FolderBrowserWorker::list. */
    void listed(const QVariantMap &result);

private Q_SLOTS:
    void onListed(int requestId, const QVariantMap &result);

private:
    Q_DISABLE_COPY(FolderBrowser)

    QThread m_thread;
    FolderBrowserWorker *m_worker;
    int m_requestId;
    int m_answeredId;
    bool m_started;
};

#endif

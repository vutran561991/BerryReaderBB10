#include "folderbrowser.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>

#include "core/librarypaths.h"

using namespace berryreader::core;

FolderBrowserWorker::FolderBrowserWorker()
    : QObject(0)
{
}

QVariantMap FolderBrowserWorker::list(const QString &path) const
{
    QVariantMap result;
    result.insert("ok", true);
    result.insert("parent", QString());
    result.insert("selectable", false);
    result.insert("books", 0);
    result.insert("truncated", false);
    QVariantList entries;

    if (path.isEmpty()) {
        const QString internalRoot = m_volumes.primaryInternalRoot();
        const QString sdRoot = m_volumes.primarySdRoot();
        result.insert("path", QString());
        if (!internalRoot.isEmpty() && QFileInfo(internalRoot).isDir()) {
            QVariantMap e;
            e.insert("name", QString("device"));
            e.insert("path", internalRoot);
            entries << e;
        }
        const bool sdPresent = !sdRoot.isEmpty() && QFileInfo(sdRoot).isDir();
        if (sdPresent) {
            QVariantMap e;
            e.insert("name", QString("sd"));
            e.insert("path", sdRoot);
            entries << e;
        }
        result.insert("sdPresent", sdPresent);
        result.insert("entries", entries);
        return result;
    }

    // Resolve links first: the volume rule is applied to where the folder really is.
    const QString resolved = QFileInfo(path).canonicalFilePath();
    const QFileInfo info(resolved);
    if (resolved.isEmpty() || !info.isDir() || !info.isReadable() || !m_volumes.isAllowed(resolved)) {
        result.insert("ok", false);
        result.insert("path", QString());
        result.insert("entries", entries);
        return result;
    }
    result.insert("path", resolved);
    result.insert("selectable", true);
    const QString parent = info.dir().absolutePath();
    // Above a storage root there is nothing to browse: go back to the roots view.
    result.insert("parent", (parent != resolved && m_volumes.isAllowed(parent)) ? parent : QString());

    const QDir dir(resolved);
    const QFileInfoList subs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable,
                                                 QDir::Name | QDir::IgnoreCase);
    for (int i = 0; i < subs.size(); ++i) {
        const QFileInfo &sub = subs.at(i);
        if (sub.isSymLink() || sub.fileName().startsWith(QLatin1Char('.')) ||
            !isSafePathComponent(sub.fileName().toUtf8().constData())) {
            continue;
        }
        if (entries.size() >= kMaxEntries) {
            result.insert("truncated", true);
            break;
        }
        QVariantMap e;
        e.insert("name", sub.fileName());
        e.insert("path", sub.absoluteFilePath());
        entries << e;
    }
    QStringList filters;
    filters << "*.epub" << "*.txt" << "*.mobi" << "*.prc" << "*.azw3";
    result.insert("books", dir.entryList(filters, QDir::Files | QDir::Readable).size());
    result.insert("entries", entries);
    return result;
}

void FolderBrowserWorker::listFolder(const QString &path, int requestId)
{
    emit listed(requestId, list(path));
}

FolderBrowser::FolderBrowser(QObject *parent)
    : QObject(parent)
    , m_worker(new FolderBrowserWorker)
    , m_requestId(0)
    , m_answeredId(0)
    , m_started(false)
{
    m_worker->moveToThread(&m_thread);
    connect(m_worker, SIGNAL(listed(int, QVariantMap)), this, SLOT(onListed(int, QVariantMap)));
}

FolderBrowser::~FolderBrowser()
{
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
}

bool FolderBrowser::busy() const
{
    return m_requestId != m_answeredId;
}

void FolderBrowser::open(const QString &path)
{
    if (!m_started) {
        m_started = true;
        m_thread.start(QThread::LowPriority);
    }
    const bool wasBusy = busy();
    ++m_requestId;
    if (!wasBusy) {
        emit busyChanged();
    }
    QMetaObject::invokeMethod(m_worker, "listFolder", Qt::QueuedConnection,
                              Q_ARG(QString, path), Q_ARG(int, m_requestId));
}

void FolderBrowser::onListed(int requestId, const QVariantMap &result)
{
    if (requestId != m_requestId) {
        return;   // an older request: the user already went somewhere else
    }
    m_answeredId = requestId;
    emit busyChanged();
    emit listed(result);
}

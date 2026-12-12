#include "storageusage.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QStringList>

#include "core/bytesize.h"

using namespace berryreader::core;

namespace {

const int kMaxDepth = 12;

/** Adds the sizes of the regular files under `path`; counts every entry against `*budget`. */
qulonglong dirSize(const QString &path, int depth, int *budget)
{
    qulonglong total = 0;
    if (path.isEmpty() || depth > kMaxDepth) {
        return 0;
    }
    const QFileInfoList entries =
        QDir(path).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (int i = 0; i < entries.size(); ++i) {
        if (*budget <= 0) {
            return total;
        }
        --*budget;
        if (entries.at(i).isDir()) {
            total += dirSize(entries.at(i).absoluteFilePath(), depth + 1, budget);
        } else {
            total += static_cast<qulonglong>(entries.at(i).size());
        }
    }
    return total;
}

} // namespace

StorageUsageWorker::StorageUsageWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
{
}

QVariantMap StorageUsageWorker::measure(const StoragePaths &paths)
{
    int budget = kMaxEntries;
    qulonglong layout = 0;
    const QString library = paths.libraryDirectory();
    const QFileInfoList folders =
        QDir(library).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (int i = 0; i < folders.size() && budget > 0; ++i) {
        const QString id = folders.at(i).fileName();
        // An invalid book id gives an empty path (not a book folder): skipped, never guessed.
        layout += dirSize(paths.layoutCacheDirectory(id), 0, &budget);
    }
    // The prepared books (BBIF generations and their staging) live in shared storage.
    const qulonglong content = dirSize(paths.bbifRoot(), 0, &budget);
    QVariantMap result;
    result.insert("content", content);
    result.insert("layoutCache", layout);
    result.insert("covers", dirSize(paths.coversRoot(), 0, &budget));
    result.insert("fonts", dirSize(paths.fontsDirectory(), 0, &budget));
    result.insert("truncated", budget <= 0);
    return result;
}

void StorageUsageWorker::compute(int token)
{
    emit computed(token, measure(m_paths));
}

StorageUsage::StorageUsage(const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_worker(new StorageUsageWorker(storageRoot))
    , m_started(false)
    , m_busy(false)
    , m_ready(false)
    , m_truncated(false)
    , m_token(0)
{
    m_worker->moveToThread(&m_thread);
    connect(m_worker, SIGNAL(computed(int, QVariantMap)), this, SLOT(onComputed(int, QVariantMap)));
}

StorageUsage::~StorageUsage()
{
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
}

bool StorageUsage::busy() const { return m_busy; }
bool StorageUsage::ready() const { return m_ready; }
bool StorageUsage::truncated() const { return m_truncated; }
QString StorageUsage::contentText() const { return m_content; }
QString StorageUsage::layoutCacheText() const { return m_layoutCache; }
QString StorageUsage::coversText() const { return m_covers; }
QString StorageUsage::fontsText() const { return m_fonts; }

void StorageUsage::refresh()
{
    if (m_busy) {
        return;
    }
    if (!m_started) {
        m_started = true;
        m_thread.start(QThread::LowPriority);
    }
    m_busy = true;
    emit stateChanged();
    QMetaObject::invokeMethod(m_worker, "compute", Qt::QueuedConnection, Q_ARG(int, ++m_token));
}

void StorageUsage::onComputed(int token, const QVariantMap &result)
{
    if (token != m_token) {
        return;
    }
    m_content = sizeText(result.value("content").toULongLong());
    m_layoutCache = sizeText(result.value("layoutCache").toULongLong());
    m_covers = sizeText(result.value("covers").toULongLong());
    m_fonts = sizeText(result.value("fonts").toULongLong());
    m_truncated = result.value("truncated").toBool();
    m_ready = true;
    m_busy = false;
    emit stateChanged();
}

QString StorageUsage::sizeText(qulonglong bytes)
{
    const ByteSizeParts parts = byteSizeParts(bytes);
    const qulonglong whole = static_cast<qulonglong>(parts.whole);
    switch (parts.unit) {
    case kByteUnitB:
        return tr("%1 B").arg(whole);
    case kByteUnitKB:
        return tr("%1 KB").arg(whole);
    case kByteUnitMB:
        return tr("%1.%2 MB").arg(whole).arg(parts.tenths);
    case kByteUnitGB:
        break;
    }
    return tr("%1.%2 GB").arg(whole).arg(parts.tenths);
}

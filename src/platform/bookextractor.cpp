#include "bookextractor.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>

#include "bbifyield.h"
#include "core/ziparchive.h"
#include "core/zipextractor.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

/**
 * Writes extracted entries below one folder. Each resolved path is checked once more to
 * be inside the folder (names were already checked by the core policy), an existing file
 * is never overwritten, and symbolic links are never created.
 */
class FolderSink : public ZipSink
{
public:
    FolderSink(const QString &root, const QAtomicInt *cancel, IBbifProgressSink *yieldSink)
        : m_root(QDir::cleanPath(root))
        , m_cancel(cancel)
        , m_yield(yieldSink)
    {
    }

    ~FolderSink()
    {
        if (m_file.isOpen()) {
            m_file.close();
        }
    }

    bool createDirectory(const std::string &path)
    {
        const QString full = resolve(path);
        return !full.isEmpty() && QDir().mkpath(full);
    }

    bool beginFile(const std::string &path)
    {
        const QString full = resolve(path);
        if (full.isEmpty() || !QDir().mkpath(QFileInfo(full).path())) {
            return false;
        }
        const QFileInfo existing(full);
        if (existing.exists() || existing.isSymLink()) {
            return false;
        }
        m_file.setFileName(full);
        return m_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Unbuffered);
    }

    bool write(const char *data, std::size_t size)
    {
        return m_file.write(data, static_cast<qint64>(size)) == static_cast<qint64>(size);
    }

    bool endFile()
    {
        m_file.close();
        return m_file.error() == QFile::NoError;
    }

    bool cancelled() const
    {
        return bbifStopped(m_cancel, m_yield);
    }

private:
    /** Absolute path for a checked relative entry path, or empty when it is not inside. */
    QString resolve(const std::string &path) const
    {
        const QString full = QDir::cleanPath(
            m_root + "/" + QString::fromUtf8(path.data(), static_cast<int>(path.size())));
        return full.startsWith(m_root + "/") ? full : QString();
    }

    QString m_root;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_yield;
    QFile m_file;
};

bool onUiThread()
{
    const QCoreApplication *app = QCoreApplication::instance();
    return app && QThread::currentThread() == app->thread();
}

} // namespace

BookExtractor::BookExtractor(const StoragePaths &paths)
    : m_paths(paths)
{
}

BookExtractOutcome BookExtractor::extractEpub(const QString &archivePath, const QString &bookId,
                                              const QAtomicInt *cancel,
                                              IBbifProgressSink *yieldSink) const
{
    BookExtractOutcome outcome;
    const QString fileName = QFileInfo(archivePath).fileName();
    if (onUiThread()) {
        outcome.error = kZipErrorThread;
        outcome.detail = "refused on the UI thread";
        qWarning() << "[extract] refused on the UI thread:" << fileName;
        return outcome;
    }
    const QString target = m_paths.extractDirectory(bookId);
    if (target.isEmpty() || !m_paths.ensureImportLayout() || !ImportJob::removeTree(target) ||
        !QDir().mkpath(target)) {
        outcome.error = kZipErrorWrite;
        outcome.detail = "cannot prepare the extract folder";
        qWarning() << "[extract]" << outcome.detail << "for book" << bookId;
        return outcome;
    }

    QElapsedTimer timer;
    timer.start();
    ZipExtractResult result;
    {
        ZipArchive archive;
        if (!archive.open(QFile::encodeName(archivePath).constData())) {
            result.error = kZipErrorOpen;
        } else {
            FolderSink sink(target, cancel, yieldSink);
            result = extractZip(archive, ZipLimits(), true, &sink);
        }
    }
    outcome.extractMs = timer.elapsed();
    outcome.error = result.error;
    outcome.files = static_cast<int>(result.files);
    outcome.bytes = static_cast<qint64>(result.bytes);
    if (result.error != kZipOk) {
        outcome.detail = QString("%1 at entry \"%2\"").arg(zipErrorName(result.error))
                             .arg(QString::fromLatin1(result.entry.c_str()));
        if (!ImportJob::removeTree(target)) {
            outcome.detail += "; partial output not removed";
        }
        // Only the file name: the full path can contain the user's folder names.
        qWarning() << "[extract] failed" << fileName << outcome.detail;
        return outcome;
    }
    outcome.directory = target;
    qDebug() << "[extract] done" << fileName << "files" << outcome.files << "bytes"
             << outcome.bytes << "ms" << outcome.extractMs;
    return outcome;
}

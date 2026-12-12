#include "durablefs.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "bbifyield.h"
#include "faultinject.h"

using berryreader::core::DirSyncResult;
using berryreader::core::kDirSyncDone;
using berryreader::core::kDirSyncFailed;
using berryreader::core::kDirSyncUnsupported;

namespace {

QString errnoText()
{
    return QString::fromLocal8Bit(std::strerror(errno));
}

/** Errors that mean "this file system cannot fsync a directory", not "the disk failed". */
bool isUnsupportedErrno(int err)
{
    return err == EINVAL || err == ENOSYS || err == EBADF || err == EISDIR || err == EACCES ||
           err == EPERM || err == ENOTSUP;
}

QString parentOf(const QString &path)
{
    return QFileInfo(path).absoluteDir().absolutePath();
}

} // namespace

StagingCommitOps::StagingCommitOps(const QString &stagingDir, const QString &finalDir,
                                   const QAtomicInt *cancel, IBbifProgressSink *sink)
    : m_staging(stagingDir)
    , m_final(finalDir)
    , m_cancel(cancel)
    , m_sink(sink)
    , m_loggedUnsupported(false)
{
}

bool StagingCommitOps::cancelled()
{
    return bbifStopped(m_cancel, m_sink);
}

bool StagingCommitOps::syncFile(const QString &path, QString *error)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR);
    if (fd < 0) {
        *error = "open for fsync: " + errnoText();
        return false;
    }
    const bool ok = ::fsync(fd) == 0;
    if (!ok) {
        *error = "fsync file: " + errnoText();
    }
    ::close(fd);
    return ok;
}

DirSyncResult StagingCommitOps::syncDirectory(const QString &path, QString *error)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY);
    if (fd < 0) {
        const int err = errno;
        *error = "open directory for fsync: " + errnoText();
        return err == ENOENT ? kDirSyncFailed : kDirSyncUnsupported;
    }
    DirSyncResult result = kDirSyncDone;
    if (::fsync(fd) != 0) {
        const int err = errno;
        *error = "fsync directory: " + errnoText();
        result = isUnsupportedErrno(err) ? kDirSyncUnsupported : kDirSyncFailed;
    }
    ::close(fd);
    return result;
}

bool StagingCommitOps::listTree(const QString &root, QStringList *files, QStringList *dirs)
{
    const QFileInfo rootInfo(root);
    if (!rootInfo.isDir() || rootInfo.isSymLink()) {
        return false;
    }
    dirs->append(root);
    const QFileInfoList entries = QDir(root).entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (int i = 0; i < entries.size(); ++i) {
        const QFileInfo &entry = entries.at(i);
        if (entry.isSymLink()) {
            return false;
        }
        if (entry.isDir()) {
            if (!listTree(entry.absoluteFilePath(), files, dirs)) {
                return false;
            }
        } else {
            files->append(entry.absoluteFilePath());
        }
    }
    return true;
}

bool StagingCommitOps::syncFiles()
{
    if (BR_FAULT(kFaultCommitBeforeSync)) {
        m_error = "injected stop before the file sync";
        return false;
    }
    QStringList files;
    QStringList dirs;
    if (!listTree(m_staging, &files, &dirs)) {
        m_error = "staging tree has a symlink or cannot be listed";
        return false;
    }
    for (int i = 0; i < files.size(); ++i) {
        // A yield point between files: a long book has many resources to sync.
        if (bbifStopped(m_cancel, m_sink)) {
            m_error = "stopped while syncing files";
            return false;
        }
        if (!syncFile(files.at(i), &m_error)) {
            return false;
        }
    }
    return true;
}

DirSyncResult StagingCommitOps::syncDirectories()
{
    QStringList files;
    QStringList dirs;
    if (!listTree(m_staging, &files, &dirs)) {
        m_error = "staging tree has a symlink or cannot be listed";
        return kDirSyncFailed;
    }
    // Deepest first: a child directory entry is durable before its parent lists it.
    for (int i = dirs.size() - 1; i >= 0; --i) {
        if (bbifStopped(m_cancel, m_sink)) {
            m_error = "stopped while syncing directories";
            return kDirSyncFailed;
        }
        const DirSyncResult r = syncDirectory(dirs.at(i), &m_error);
        if (r == kDirSyncUnsupported) {
            if (!m_loggedUnsupported) {
                m_loggedUnsupported = true;
                qDebug() << "[durable] directory fsync unsupported here:" << m_error
                         << "(weaker guarantee)";
            }
            return kDirSyncUnsupported;
        }
        if (r == kDirSyncFailed) {
            return r;
        }
    }
    return kDirSyncDone;
}

bool StagingCommitOps::renameIntoPlace()
{
    if (BR_FAULT(kFaultCommitBeforeRename)) {
        m_error = "injected stop before the rename";
        return false;
    }
    if (std::rename(QFile::encodeName(m_staging).constData(),
                    QFile::encodeName(m_final).constData()) != 0) {
        m_error = "rename generation: " + errnoText();
        return false;
    }
    // Reported as a failed rename step; the folder is already in place and stays (a crash here).
    if (BR_FAULT(kFaultCommitAfterRename)) {
        m_error = "injected stop after the rename";
        return false;
    }
    return true;
}

DirSyncResult StagingCommitOps::syncParent()
{
    const DirSyncResult r = syncDirectory(parentOf(m_final), &m_error);
    if (r == kDirSyncUnsupported && !m_loggedUnsupported) {
        m_loggedUnsupported = true;
        qDebug() << "[durable] parent directory fsync unsupported here:" << m_error
                 << "(weaker guarantee)";
    }
    return r;
}

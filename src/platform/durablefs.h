#ifndef BERRYREADER_PLATFORM_DURABLEFS_H
#define BERRYREADER_PLATFORM_DURABLEFS_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "bbifbuilder.h"
#include "core/durablecommit.h"

/**
 * Real file-system effects of the durable commit. The order lives in
 * core::runDurableCommit; this class is the platform half: fsync of every file and directory of a
 * staged generation, the atomic rename, and the fsync of the parent.
 *
 * Directory fsync is not available everywhere (the SD card is FAT/exFAT): a call that the file
 * system rejects reports kDirSyncUnsupported, which the core accepts as a weaker guarantee and
 * which is logged once per instance. A real I/O error is kDirSyncFailed and stops the commit. A
 * yield point (pause, cancel) sits before each step. Runs on the builder thread.
 */
class StagingCommitOps : public berryreader::core::IDurableOps
{
public:
    /**
     * @param stagingDir the staged generation (a folder with files and the resources subfolder)
     * @param finalDir   where it is renamed to; its parent folder must exist
     * @param cancel     the caller's cancel flag (may be null)
     * @param sink       the yield hook (may be null)
     */
    StagingCommitOps(const QString &stagingDir, const QString &finalDir,
                     const QAtomicInt *cancel, IBbifProgressSink *sink);

    bool cancelled();
    bool syncFiles();
    berryreader::core::DirSyncResult syncDirectories();
    bool renameIntoPlace();
    berryreader::core::DirSyncResult syncParent();

    /** English technical detail of the last failure (log only). */
    const QString &error() const { return m_error; }

    /** fsync of one file (opened read-write, no truncation). False with errno text in `error`. */
    static bool syncFile(const QString &path, QString *error);
    /** fsync of one directory; see the class comment for the three results. */
    static berryreader::core::DirSyncResult syncDirectory(const QString &path, QString *error);
    /**
     * Lists every file and directory below `root` (not following symlinks) and `root` itself in
     * `dirs`. False when a symlink or an unreadable folder is found: a staged generation never has
     * one.
     */
    static bool listTree(const QString &root, QStringList *files, QStringList *dirs);

private:
    QString m_staging;
    QString m_final;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
    QString m_error;
    bool m_loggedUnsupported;
};

#endif

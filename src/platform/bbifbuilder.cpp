#include "bbifbuilder.h"

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>
#include <QtCore/QUuid>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/statvfs.h>

#include "bbifdigest.h"
#include "bbifformatadapters.h"
#include "bbifyield.h"
#include "bookextractor.h"
#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/bbifwriter.h"
#include "core/durablecommit.h"
#include "core/epubpackage.h"
#include "core/importpolicy.h"
#include "core/mobiunpack.h"
#include "epubxml.h"
#include "extractlock.h"
#include "durablefs.h"
#include "faultinject.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

/**
 * Removes a folder when it goes out of scope unless keep() was called. A build that is only
 * paused never leaves its scope (the sink blocks in place), so staging stays; a failure or a
 * cancel leaves the scope without keep() and the folder is removed.
 */
class FolderGuard
{
public:
    explicit FolderGuard(const QString &path) : m_path(path), m_keep(false) {}
    ~FolderGuard() { if (!m_keep) ImportJob::removeTree(m_path); }
    void keep() { m_keep = true; }

private:
    FolderGuard(const FolderGuard &);
    FolderGuard &operator=(const FolderGuard &);
    QString m_path;
    bool m_keep;
};

bool isStopped(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    return bbifStopped(cancel, sink);
}

/**
 * True when a stop was already observed, without waiting. bbifStopped() would block while the
 * sink is paused (pause in place), which a failure path must never do, so this reads the sink's
 * recorded stop, the cancel flag and the cancelled state only. A write that failed because of a
 * stop must be reported as a cancel, not as a build error.
 */
bool stopObserved(const FileBbifWriteSink &writeSink, const QAtomicInt *cancel,
                  const IBbifProgressSink *sink)
{
    return writeSink.stopped() || (cancel && int(*cancel) != 0) || (sink && sink->stopRequested());
}

/** Free bytes for a non-privileged process on the volume holding `path`, or -1. */
qint64 freeBytesAt(const QString &path)
{
    struct statvfs info;
    if (statvfs(QFile::encodeName(path).constData(), &info) != 0) {
        return -1;
    }
    return static_cast<qint64>(info.f_bavail) * static_cast<qint64>(info.f_frsize);
}

bool onUiThread()
{
    const QCoreApplication *app = QCoreApplication::instance();
    return app && QThread::currentThread() == app->thread();
}

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

void fail(BbifBuildOutcome *outcome, ParseError error, const QString &detail)
{
    outcome->error = error;
    outcome->detail = detail;
}

bool writeTextFile(const QString &path, const std::string &content)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 want = static_cast<qint64>(content.size());
    const bool ok = out.write(content.data(), want) == want && out.flush();
    out.close();
    return ok && out.error() == QFile::NoError;
}

class MobiFolderSink : public MobiSink
{
public:
    MobiFolderSink(const QString &folder, const QAtomicInt *cancel, IBbifProgressSink *sink)
        : m_folder(folder), m_cancel(cancel), m_sink(sink) {}

    bool writeFile(const std::string &name, const unsigned char *data, std::size_t size)
    {
        if (name.empty() || name[0] == '.' || name.find('/') != std::string::npos ||
            name.find('\\') != std::string::npos) {
            return false;
        }
        QFile out(m_folder + "/" + fromStd(name));
        const qint64 want = static_cast<qint64>(size);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            out.write(reinterpret_cast<const char *>(data), want) != want) {
            return false;
        }
        out.close();
        return out.error() == QFile::NoError;
    }

    bool cancelled() const { return isStopped(m_cancel, m_sink); }

private:
    QString m_folder;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
};

} // namespace

BbifBuilder::BbifBuilder(const StoragePaths &paths)
    : m_paths(paths)
{
}

QString BbifBuilder::newGenerationId()
{
    QString hex = QUuid::createUuid().toString();
    hex.remove('{');
    hex.remove('}');
    hex.remove('-');
    return "g1-" + hex.left(16);
}

BbifBuildOutcome BbifBuilder::build(const QString &bookId, const QString &format,
                                    const QString &originalFile, const QString &sourceSha256,
                                    const QAtomicInt *cancel, IBbifProgressSink *sink) const
{
    BbifBuildOutcome outcome;
    if (onUiThread()) {
        fail(&outcome, kParseErrorThread, "refused on the UI thread");
        return outcome;
    }
    const QFileInfo origInfo(originalFile);
    if (!origInfo.isFile() || origInfo.isSymLink()) {
        fail(&outcome, kParseErrorInvalid, "original book file is missing");
        return outcome;
    }
    const QString generation = newGenerationId();
    const QString staging = m_paths.bbifStagingDirectory(bookId);
    const QString optParent = m_paths.optimizedDirectory(bookId);
    const QString finalDir = m_paths.optimizedGenerationDirectory(bookId, generation);
    if (staging.isEmpty() || optParent.isEmpty() || finalDir.isEmpty()) {
        fail(&outcome, kParseErrorUnpack, "invalid bookId or generation");
        return outcome;
    }

    QElapsedTimer timer;
    timer.start();
    FolderGuard stagingGuard(staging);
    if (!ImportJob::removeTree(staging) || !QDir().mkpath(staging + "/resources")) {
        fail(&outcome, kParseErrorUnpack, "cannot create BBIF staging directory");
        return outcome;
    }

    // The estimated build size from the book file size plus the 20% margin must be free.
    // Fault injection (debug builds only): a disk with no free bytes.
    const qint64 freeNow = BR_FAULT(kFaultNoFreeSpace) ? 0 : freeBytesAt(staging);
    const SpaceDecision space = checkFreeSpace(estimateBuildBytes(origInfo.size()), freeNow);
    if (space == kSpaceTooLittle) {
        fail(&outcome, kParseErrorUnpack, "no_space: not enough free space for the BBIF build");
        return outcome;
    }
    if (space == kSpaceUnknown) {
        qWarning() << "[bbif] free space unknown, building anyway";
    }

    FileBbifWriteSink writeSink;
    writeSink.setYield(cancel, sink);
    if (!writeSink.open(staging)) {
        if (stopObserved(writeSink, cancel, sink)) {
            fail(&outcome, kParseErrorCancelled, "cancelled");
            return outcome;
        }
        fail(&outcome, kParseErrorUnpack, "cannot open BBIF output files in staging");
        return outcome;
    }
    BbifWriter writer(&writeSink);
    if (!writer.begin()) {
        writeSink.close();
        if (stopObserved(writeSink, cancel, sink)) {
            fail(&outcome, kParseErrorCancelled, "cancelled");
            return outcome;
        }
        fail(&outcome, kParseErrorUnpack, "cannot initialize BBIF binary headers");
        return outcome;
    }

    BbifManifest manifest;
    manifest.generation = toStd(generation);
    manifest.sourceSha256 = toStd(sourceSha256);
    std::vector<BbifTocEntry> toc;
    ParseError convErr = kParseOk;
    QString convDetail;

    if (format == "txt") {
        convErr = convertTxtToBbif(originalFile, cancel, sink, &writer, &manifest, &convDetail);
    } else if (format == "epub") {
        // One user of the book's extract folder at a time (a rebuild may run for this book).
        const ExtractFolderLock folderLock(bookId, cancel);
        BookExtractOutcome ex;
        if (!folderLock.locked()) {
            ex.error = folderLock.cancelled() ? kZipErrorCancelled : kZipErrorWrite;
            ex.detail = "the extract folder of this book is in use by another job";
        } else {
            ex = BookExtractor(m_paths).extractEpub(originalFile, bookId, cancel, sink);
        }
        if (ex.error != kZipOk) {
            convErr = parseErrorForZip(ex.error);
            convDetail = ex.detail;
        } else {
            FolderGuard extractGuard(ex.directory);
            QString err;
            std::string rootfile;
            std::string opfPath;
            if (!epubxml::readContainer(ex.directory + "/META-INF/container.xml", &rootfile, &err) ||
                !resolveHref(std::string(), rootfile, &opfPath, 0)) {
                convErr = kParseErrorInvalid;
                convDetail = err.isEmpty() ? QString::fromLatin1("invalid container.xml") : err;
            } else {
                convErr = convertPackageToBbif(ex.directory, opfPath, originalFile, staging,
                                               cancel, sink, &writer, &manifest, &toc, &convDetail);
            }
        }
    } else if (format == "mobi" || format == "prc" || format == "azw3") {
        const QString extractRoot = m_paths.extractDirectory(bookId);
        const ExtractFolderLock folderLock(bookId, cancel);
        if (!folderLock.locked()) {
            convErr = folderLock.cancelled() ? kParseErrorCancelled : kParseErrorUnpack;
            convDetail = "the extract folder of this book is in use by another job";
        } else if (extractRoot.isEmpty() || !ImportJob::removeTree(extractRoot) ||
                   !QDir().mkpath(extractRoot)) {
            convErr = kParseErrorUnpack;
            convDetail = "cannot create MOBI extraction directory";
        } else {
            FolderGuard extractGuard(extractRoot);
            MobiFolderSink mobiSink(extractRoot, cancel, sink);
            const QByteArray encoded = QFile::encodeName(originalFile);
            const MobiUnpackResult unpacked =
                unpackMobi(std::string(encoded.constData(), encoded.size()), &mobiSink);
            if (unpacked.error != kParseOk) {
                convErr = unpacked.error;
                convDetail = fromStd(unpacked.detail);
            } else if (unpacked.flavour == kMobiFlavourPalmDoc) {
                convErr = convertTxtToBbif(extractRoot + "/" + fromStd(unpacked.textFile),
                                           cancel, sink, &writer, &manifest, &convDetail);
            } else {
                convErr = convertPackageToBbif(extractRoot, unpacked.packageFile, originalFile,
                                               staging, cancel, sink, &writer, &manifest, &toc,
                                               &convDetail);
            }
        }
    } else {
        convErr = kParseErrorInvalid;
        convDetail = "unsupported format for BBIF: " + format;
    }

    // Fault injection (debug builds only): the book file became unreadable (SD card pulled). The hook is
    // evaluated first so its hit does not depend on the real conversion result (the real read may
    // already have failed when the file was moved away).
    const bool injectedReadError = BR_FAULT(kFaultSourceRead);
    if (convErr == kParseOk && injectedReadError) {
        convErr = kParseErrorUnpack;
        convDetail = "source read error (injected)";
    }
    if (convErr != kParseOk) {
        writeSink.close();
        // A stop inside a content write surfaces as a write error: report it as the cancel it is.
        if (writeSink.stopped()) {
            convErr = kParseErrorCancelled;
            convDetail = "cancelled";
        }
        fail(&outcome, convErr, convDetail);
        return outcome;
    }
    if (isStopped(cancel, sink)) {
        writeSink.close();
        fail(&outcome, kParseErrorCancelled, "cancelled");
        return outcome;
    }
    if (!writer.finish()) {
        writeSink.close();
        if (stopObserved(writeSink, cancel, sink)) {
            fail(&outcome, kParseErrorCancelled, "cancelled");
            return outcome;
        }
        fail(&outcome, kParseErrorUnpack, "failed to finalize BBIF binary files");
        return outcome;
    }
    writeSink.close();

    manifest.chapterCount = static_cast<unsigned long>(manifest.chapters.size());
    manifest.blockCount = writer.totalBlocks();
    const std::string manifestText = serializeBbifManifest(manifest);
    const std::string tocText = serializeBbifToc(toc);
    if (!writeTextFile(staging + "/manifest.json", manifestText) ||
        !writeTextFile(staging + "/toc.json", tocText)) {
        fail(&outcome, kParseErrorUnpack, "failed to write manifest.json or toc.json");
        return outcome;
    }

    // Digests of the four small files, from the bytes just written (yield points between files).
    const BbifDigestResult hashed = bbifDigestGeneration(staging, &manifestText, &tocText, cancel,
                                                         sink, &outcome.digests);
    if (hashed != kBbifDigestOk) {
        outcome.digests = BbifDigests();
        if (hashed == kBbifDigestStopped) {
            fail(&outcome, kParseErrorCancelled, "cancelled");
        } else {
            fail(&outcome, kParseErrorUnpack, "cannot compute the BBIF digests");
        }
        return outcome;
    }

    if (!QFileInfo(m_paths.bookDirectory(bookId)).isDir() || !QDir().mkpath(optParent)) {
        outcome.digests = BbifDigests();
        fail(&outcome, kParseErrorUnpack, "book directory missing for atomic BBIF commit");
        return outcome;
    }
    ImportJob::removeTree(finalDir);

    // Durable commit: fsync files, fsync directories, rename, fsync the parent. The caller's
    // validation and the database update follow, so a kill here leaves the old generation active.
    StagingCommitOps ops(staging, finalDir, cancel, sink);
    const DurableOutcome durable = runDurableCommit(&ops, assumeDirectorySync(toStd(finalDir)));
    if (durable.result != kDurableOk) {
        outcome.digests = BbifDigests();
        // A stop that interrupted a sync step makes the step fail: it is still a cancel (the job
        // token was invalidated or the app is closing), so it must not count as a failed attempt.
        const bool stopped = durable.result == kDurableCancelled ||
                             (cancel && int(*cancel) != 0) || (sink && sink->stopRequested());
        if (stopped) {
            // The folder name is new for this build and nothing references it: after the rename it
            // is the final folder, so a stop removes it (before the rename there is nothing to remove).
            ImportJob::removeTree(finalDir);
            fail(&outcome, kParseErrorCancelled, "cancelled");
        } else {
            // After the rename the folder is the final one: remove it, it is not referenced.
            if (durable.failedStep == kDurableSyncParent) {
                ImportJob::removeTree(finalDir);
            }
            fail(&outcome, kParseErrorUnpack,
                 QString("durable commit failed at %1: %2")
                     .arg(QString::fromLatin1(durableStepName(durable.failedStep)))
                     .arg(ops.error()));
        }
        return outcome;
    }
    outcome.weakerDurability = durable.weakerGuarantee;
    stagingGuard.keep();

    outcome.generation = generation;
    outcome.chapters = static_cast<int>(manifest.chapterCount);
    outcome.blocks = manifest.blockCount;
    outcome.resources = static_cast<int>(manifest.resources.size());
    outcome.warnings = manifest.warnings;
    outcome.ms = timer.elapsed();
    qDebug() << "[bbif] built" << bookId << "gen" << generation << "chapters" << outcome.chapters
             << "blocks" << outcome.blocks << "resources" << outcome.resources
             << "ms" << outcome.ms << "weaker durability" << outcome.weakerDurability;
    return outcome;
}

#include "libraryscanner.h"

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>

#include "bookrepository.h"
#include "bookregistrar.h"
#include "core/availability.h"
#include "core/librarypaths.h"

using namespace berryreader::core;

namespace {

const int kSourceBatch = 500;
/** Unchanged files between two throttle calls (a listing is cheap but not free). */
const int kUnchangedPerSlice = 100;

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/** The way back from `toStd`: the std side holds UTF-8, never Latin-1 (`fromStdString` would mangle it). */
QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/** Everything one scan run shares. */
struct Run {
    Run(const StoragePaths &paths, const QString &connection, const QAtomicInt *c, IScanThrottle *t,
        IScanSink *s)
        : registrar(paths, connection), folders(connection), cancel(c), throttle(t), sink(s)
        , sinceBatch(0), sinceSlice(0) {}

    BookRegistrar registrar;
    LibraryFolderRepository folders;
    const QAtomicInt *cancel;
    IScanThrottle *throttle;
    IScanSink *sink;
    ScanSummary summary;
    int sinceBatch;
    int sinceSlice;

    bool stop()
    {
        if (cancel && int(*cancel) != 0) {
            summary.cancelled = true;
        }
        return summary.cancelled;
    }
    void batch(bool force)
    {
        if (sink && (force || sinceBatch >= LibraryScanner::kBatchFiles)) {
            sink->scanBatch(summary);
            sinceBatch = 0;
        }
    }
    /** One pacing point; false when the throttle asked to stop. */
    bool slice()
    {
        sinceSlice = 0;
        if (throttle && !throttle->afterSlice()) {
            summary.cancelled = true;
        }
        return !stop();
    }
};

void tally(Run *run, const RegisterOutcome &out)
{
    ScanSummary &s = run->summary;
    ++s.filesHashed;
    s.bytesHashed += out.bytes;
    switch (out.status) {
    case kRegisteredNew: ++s.booksRegistered; break;
    case kRegisteredFailedBook: ++s.failedBooks; break;
    case kRegisteredDuplicate: ++s.duplicates; break;
    case kRegisteredRelinked: ++s.relinked; break;
    case kRegisteredUpdated: ++s.updated; break;
    case kRegisterLimit: s.limitReached = true; break;
    case kRegisterCancelled: s.cancelled = true; break;
    case kRegisterError:
        ++s.errors;
        qWarning() << "[scan] a file was not registered:" << out.detail;
        break;
    }
}

/** Registers one candidate unless it is unchanged. `known` is the stored row of this place, if any. */
void handleCandidate(Run *run, const QFileInfo &info, qint64 folderId, const QString &storedPath,
                     const QString &volumeKind, const BookSourceRecord *known)
{
    ScanSummary &s = run->summary;
    ++s.filesListed;
    ++run->sinceBatch;
    const qint64 mtime = qint64(info.lastModified().toTime_t());
    const ScanFileVerdict verdict = classifyScannedFile(
        known != 0, known ? static_cast<unsigned long long>(known->size) : 0,
        known ? known->mtime : 0, static_cast<unsigned long long>(info.size()), mtime);
    if (verdict == kScanUnchanged) {
        ++s.filesUnchanged;
        if (++run->sinceSlice >= kUnchangedPerSlice) {
            run->slice();
        }
        return;
    }
    if (!known && s.limitReached) {
        // The limit stopped new books: do not hash what cannot be registered.
        ++s.skippedByLimit;
        return;
    }
    RegisterRequest request;
    request.absolutePath = info.absoluteFilePath();
    request.folderId = folderId;
    request.storedPath = storedPath;
    request.volumeKind = volumeKind;
    if (known) {
        request.hasKnownSource = true;
        request.knownSource = *known;
    }
    QElapsedTimer timer;
    timer.start();
    tally(run, run->registrar.registerFile(request, run->cancel, run->throttle));
    s.registerMs += timer.elapsed();
    if (s.limitReached && !known) {
        ++s.skippedByLimit;   // this very file was the first one refused
    }
    run->slice();
    run->batch(false);
}

/** Lists one directory (depth 0 or 1) and handles every candidate book; returns the subfolders of depth 0. */
QStringList scanDirectory(Run *run, const LibraryFolderRecord &folder, const QString &sub,
                          const QHash<QString, BookSourceRecord> &known)
{
    QStringList subfolders;
    const QString dirPath = sub.isEmpty() ? folder.path : folder.path + "/" + sub;
    const QFileInfoList entries = QDir(dirPath).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
    const int depth = sub.isEmpty() ? 0 : 1;
    int seen = 0;
    for (int i = 0; i < entries.size() && !run->stop(); ++i) {
        if (++seen > LibraryScanner::kMaxScanEntries) {
            qWarning() << "[scan] a folder has more entries than the scan reads";
            break;
        }
        const QFileInfo &info = entries.at(i);
        const QString name = info.fileName();
        if (name.startsWith('.')) {
            continue;   // hidden entries (also the "._x.epub" droppings of other systems)
        }
        const ScanEntryAction action = scanEntryAction(depth, info.isDir(), info.isSymLink(), toStd(name));
        if (action == kScanDescend) {
            subfolders.append(name);
        } else if (action == kScanBook) {
            const QString rel = fromStd(scanRelativePath(toStd(sub), toStd(name)));
            if (rel.isEmpty()) {
                continue;
            }
            const QHash<QString, BookSourceRecord>::const_iterator it = known.constFind(rel);
            handleCandidate(run, info, folder.folderId, rel, folder.volumeKind,
                            it == known.constEnd() ? 0 : &it.value());
        }
    }
    return subfolders;
}

/** The stored sources of one folder, read in bounded batches, keyed by relative path. */
bool loadKnown(Run *run, qint64 folderId, QHash<QString, BookSourceRecord> *known)
{
    qint64 after = 0;
    for (;;) {
        QList<BookSourceRecord> rows;
        QString error;
        if (!run->folders.listSourcesForFolder(folderId, after, kSourceBatch, &rows, &error)) {
            qWarning() << "[scan] cannot read the stored sources:" << error;
            return false;
        }
        for (int i = 0; i < rows.size(); ++i) {
            known->insert(rows.at(i).path, rows.at(i));
            after = rows.at(i).sourceId;
        }
        if (rows.size() < kSourceBatch) {
            return true;
        }
    }
}

void scanOneFolder(Run *run, const LibraryFolderRecord &folder)
{
    ScanSummary &s = run->summary;
    const QFileInfo root(folder.path);
    if (!root.isDir() || !root.isReadable()) {
        ++s.foldersUnavailable;   // SD card removed or folder deleted: leave its books alone
        return;
    }
    QHash<QString, BookSourceRecord> known;
    if (!loadKnown(run, folder.folderId, &known)) {
        ++s.errors;
        return;
    }
    ++s.foldersScanned;
    const QStringList subfolders = scanDirectory(run, folder, QString(), known);
    for (int i = 0; i < subfolders.size() && !run->stop(); ++i) {
        // A subfolder that is a symlink never reaches this list (scanEntryAction skips it).
        scanDirectory(run, folder, subfolders.at(i), known);
    }
    if (!s.cancelled) {
        QString error;
        run->folders.setLastScan(folder.folderId, qint64(QDateTime::currentDateTime().toTime_t()), &error);
    }
    run->batch(true);
}

void checkFileSources(Run *run)
{
    ScanSummary &s = run->summary;
    qint64 after = 0;
    for (;;) {
        QList<BookSourceRecord> rows;
        QString error;
        if (!run->folders.listFileSources(after, kSourceBatch, &rows, &error)) {
            ++s.errors;
            qWarning() << "[scan] cannot read the single-file sources:" << error;
            return;
        }
        for (int i = 0; i < rows.size() && !run->stop(); ++i) {
            const BookSourceRecord &row = rows.at(i);
            after = row.sourceId;
            const QFileInfo info(row.path);
            if (!info.isFile() || info.isSymLink() || !info.isReadable()) {
                ++s.fileSourcesMissing;   // not available; nothing is deleted
                continue;
            }
            ++s.fileSourcesChecked;
            handleCandidate(run, info, -1, row.path, row.volumeKind, &row);
        }
        if (rows.size() < kSourceBatch || run->stop()) {
            return;
        }
    }
}

} // namespace

LibraryScanner::LibraryScanner(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

ScanSummary LibraryScanner::scanFolder(const LibraryFolderRecord &folder, const QAtomicInt *cancel,
                                       IScanThrottle *throttle, IScanSink *sink)
{
    QElapsedTimer timer;
    timer.start();
    Run run(m_paths, m_connection, cancel, throttle, sink);
    scanOneFolder(&run, folder);
    run.summary.totalMs = timer.elapsed();
    run.batch(true);
    return run.summary;
}

ScanSummary LibraryScanner::scanAll(const QAtomicInt *cancel, IScanThrottle *throttle,
                                    IScanSink *sink)
{
    QElapsedTimer timer;
    timer.start();
    Run run(m_paths, m_connection, cancel, throttle, sink);
    QList<LibraryFolderRecord> folders;
    QString error;
    if (!run.folders.listFolders(&folders, &error)) {
        qWarning() << "[scan] cannot read the library folders:" << error;
        ++run.summary.errors;
        return run.summary;
    }
    for (int i = 0; i < folders.size() && !run.stop(); ++i) {
        scanOneFolder(&run, folders.at(i));
    }
    if (!run.stop()) {
        checkFileSources(&run);
    }
    run.summary.totalMs = timer.elapsed();
    run.batch(true);
    return run.summary;
}

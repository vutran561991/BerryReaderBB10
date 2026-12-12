#include "librarysourcemanager.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include <string>
#include <vector>

#include "bookactivity.h"
#include "core/deleteplan.h"
#include "core/librarypaths.h"
#include "libraryfolderrepository.h"
#include "libraryworker.h"

using namespace berryreader::core;

namespace {

QString volumeLabelFor(const QString &kind)
{
    // Stable tokens, not display text: the UI maps them to translated names.
    return kind == QLatin1String("sd") ? QString::fromLatin1("sdcard") : QString::fromLatin1("device");
}

AddSourceStatus statusForFolder(AddFolderResult result)
{
    switch (result) {
    case kAddFolderOk: return kSourceAdded;
    case kAddFolderLimit: return kSourceLimit;
    case kAddFolderBadPath: return kSourceBadPath;
    case kAddFolderBadVolume: return kSourceBadVolume;
    case kAddFolderOverlaps: return kSourceOverlaps;
    }
    return kSourceError;
}

} // namespace

LibrarySourceManager::LibrarySourceManager(const StoragePaths &paths, const QString &connectionName,
                                           const LibraryVolumes &volumes)
    : m_paths(paths)
    , m_connection(connectionName)
    , m_volumes(volumes)
{
}

AddFolderOutcome LibrarySourceManager::addFolder(const QString &path)
{
    AddFolderOutcome out;
    // Resolved first: a link into shared storage is stored as the real folder, and a missing
    // folder has no canonical path at all.
    const QString resolved = QFileInfo(path).canonicalFilePath();
    const QFileInfo info(resolved);
    if (resolved.isEmpty() || !info.isDir() || !info.isReadable()) {
        out.status = kSourceBadPath;
        out.detail = "not an existing readable folder";
        return out;
    }
    LibraryFolderRepository folders(m_connection);
    QList<LibraryFolderRecord> rows;
    QString error;
    if (!folders.listFolders(&rows, &error)) {
        out.detail = "folder list: " + error;
        return out;
    }
    QStringList existing;
    for (int i = 0; i < rows.size(); ++i) {
        existing << rows.at(i).path;
    }
    const AddFolderResult verdict = m_volumes.checkFolder(existing, resolved);
    if (verdict != kAddFolderOk) {
        out.status = statusForFolder(verdict);
        out.detail = "refused by the library folder rules";
        return out;
    }
    LibraryFolderRecord row;
    // The std/core side holds UTF-8 bytes, so the way back is fromUtf8 (fromStdString decodes
    // Latin-1 and would store mojibake for a Vietnamese folder name).
    const QByteArray resolvedUtf8 = resolved.toUtf8();
    const std::string normalized = normalizeFolderPath(
        std::string(resolvedUtf8.constData(), static_cast<std::size_t>(resolvedUtf8.size())));
    row.path = QString::fromUtf8(normalized.data(), static_cast<int>(normalized.size()));
    row.volumeKind = m_volumes.kindName(resolved);
    row.volumeLabel = volumeLabelFor(row.volumeKind);
    row.state = "ACTIVE";
    if (!folders.insertFolder(row, &out.folderId, &error)) {
        out.detail = "folder insert: " + error;
        return out;
    }
    out.path = row.path;
    out.status = kSourceAdded;
    return out;
}

AddBookOutcome LibrarySourceManager::addBookFile(const QString &path, const QAtomicInt *cancel,
                                                 IScanThrottle *throttle)
{
    AddBookOutcome out;
    const QString resolved = QFileInfo(path).canonicalFilePath();
    const QFileInfo info(resolved);
    if (resolved.isEmpty() || !info.isFile() || !info.isReadable()) {
        out.status = kSourceBadPath;
        out.detail = "not an existing readable file";
        return out;
    }
    switch (m_volumes.checkFile(resolved)) {
    case kAddFileOk: break;
    case kAddFileBadPath: out.status = kSourceBadPath; return out;
    case kAddFileBadVolume: out.status = kSourceBadVolume; return out;
    case kAddFileUnsupported: out.status = kSourceUnsupported; return out;
    }
    LibraryFolderRepository folders(m_connection);
    bool known = false;
    BookSourceRecord existing;
    QString error;
    if (!folders.findSourceByPath(-1, resolved, &known, &existing, &error)) {
        out.detail = "source lookup: " + error;
        return out;
    }
    out.path = resolved;
    if (known) {
        out.status = kSourceAlreadyKnown;
        return out;
    }
    RegisterRequest request;
    request.absolutePath = resolved;
    request.folderId = -1;
    request.storedPath = resolved;
    request.volumeKind = m_volumes.kindName(resolved);
    out.registration = BookRegistrar(m_paths, m_connection).registerFile(request, cancel, throttle);
    switch (out.registration.status) {
    case kRegisteredNew:
    case kRegisteredFailedBook:
    case kRegisteredDuplicate:
    case kRegisteredRelinked:
    case kRegisteredUpdated:
        out.status = kSourceAdded;
        break;
    case kRegisterLimit: out.status = kSourceLimit; break;
    case kRegisterCancelled: out.status = kSourceCancelled; break;
    case kRegisterError: out.status = kSourceError; out.detail = out.registration.detail; break;
    }
    return out;
}

bool LibrarySourceManager::removeFolder(qint64 folderId, QStringList *removedBooks, QString *error)
{
    LibraryFolderRepository folders(m_connection);
    QStringList bookIds;
    if (!folders.booksOnlyInFolder(folderId, &bookIds, error)) {
        return false;
    }
    // The book the reader has open is never removed: the whole removal waits until it closes.
    std::vector<std::string> ids;
    for (int i = 0; i < bookIds.size(); ++i) {
        ids.push_back(std::string(bookIds.at(i).toUtf8().constData()));
    }
    const QString open = OpenBookRegistry::instance().current();
    if (!mayRemoveFolder(ids, std::string(open.toUtf8().constData()))) {
        *error = "a book of the folder is open in the reader";
        return false;
    }
    // Books first, then the folder row: a failure in between leaves the folder row in place, so
    // the user repeats the removal (a scan in between would register the files again, which is
    // harmless). Never a listed book without its files. The folder's files are never touched.
    for (int i = 0; i < bookIds.size(); ++i) {
        QString bookError;
        if (!LibraryWorker::removeBook(m_paths, m_connection, bookIds.at(i), &bookError)) {
            *error = "cannot remove a book of the folder: " + bookError;
            return false;
        }
        if (removedBooks) {
            removedBooks->append(bookIds.at(i));
        }
    }
    return folders.deleteFolder(folderId, error);
}

#include "booksourceresolver.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QList>

#include <vector>

#include "core/librarypaths.h"
#include "libraryfolderrepository.h"

using namespace berryreader::core;

namespace {

/** The legacy copy under library/<id>/original/: the first regular file that is not a symlink. */
QString legacyOriginal(const StoragePaths &paths, const QString &bookId)
{
    const QString dir = paths.originalDirectory(bookId);
    if (dir.isEmpty()) {
        return QString();
    }
    const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (int i = 0; i < files.size(); ++i) {
        if (!files.at(i).isSymLink()) {
            return files.at(i).absoluteFilePath();
        }
    }
    return QString();
}

} // namespace

BookSourceResolver::BookSourceResolver(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

Availability BookSourceResolver::checkCopy(const QString &path, qint64 registeredSize)
{
    const QFileInfo info(path);
    const bool exists = info.exists() && info.isFile() && !info.isSymLink();
    return evaluateAvailability(exists, exists && info.isReadable(),
                                static_cast<unsigned long long>(registeredSize < 0 ? 0 : registeredSize),
                                static_cast<unsigned long long>(info.size()));
}

ResolvedSource BookSourceResolver::resolve(const QString &bookId, QString *error) const
{
    ResolvedSource result;
    LibraryFolderRepository repository(m_connection);
    QString localError;
    QString *err = error ? error : &localError;
    QList<BookSourceRecord> sources;
    QList<LibraryFolderRecord> folders;
    if (!repository.listSourcesForBook(bookId, &sources, err) ||
        !repository.listFolders(&folders, err)) {
        return result;
    }
    result.sourceCount = sources.size();
    if (sources.isEmpty()) {
        const QString legacy = legacyOriginal(m_paths, bookId);
        result.legacy = true;
        if (!legacy.isEmpty()) {
            result.path = legacy;
            result.availability = kAvailable;
        }
        return result;
    }

    std::vector<BookSource> present;
    QList<QString> presentPaths;
    Availability worst = kUnavailableMissing;
    for (int i = 0; i < sources.size(); ++i) {
        const BookSourceRecord &source = sources.at(i);
        QString full = source.path;
        if (source.kind == QLatin1String("folder")) {
            full.clear();
            for (int f = 0; f < folders.size(); ++f) {
                if (folders.at(f).folderId == source.folderId) {
                    full = folders.at(f).path + "/" + source.path;
                    break;
                }
            }
        }
        if (full.isEmpty()) {
            continue;
        }
        const Availability state = checkCopy(full, source.size);
        if (state == kAvailable) {
            const VolumeKind kind = source.volumeKind == QLatin1String("sd") ? kVolumeSd
                                                                              : kVolumeInternal;
            present.push_back(BookSource(full.toUtf8().constData(), kind));
            presentPaths.append(full);
        } else if (state == kUnavailableChanged) {
            worst = kUnavailableChanged;
        }
    }
    const int chosen = chooseActiveSource(present);
    if (chosen < 0) {
        result.availability = worst;
        return result;
    }
    result.path = presentPaths.at(chosen);
    result.availability = kAvailable;
    result.volumeKind = QString::fromLatin1(volumeKindName(present[static_cast<std::size_t>(chosen)].volume));
    return result;
}

QString BookSourceResolver::filePath(const QString &bookId) const
{
    return resolve(bookId).path;
}

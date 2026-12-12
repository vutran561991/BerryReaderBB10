#include "librarysourcelist.h"

#include <QtCore/QFileInfo>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtCore/QVariantMap>

#include "booksourceresolver.h"
#include "libraryfolderrepository.h"

using namespace berryreader::core;

namespace {

const int kBatch = 500;
const int kMaxBatches = 40;

} // namespace

bool LibrarySourceList::read(const QString &connectionName, LibrarySourceListing *listing,
                             QString *error)
{
    *listing = LibrarySourceListing();
    LibraryFolderRepository repository(connectionName);
    QList<LibraryFolderRecord> folders;
    if (!repository.listFolders(&folders, error)) {
        return false;
    }
    for (int f = 0; f < folders.size(); ++f) {
        const LibraryFolderRecord &folder = folders.at(f);
        QSet<QString> books;
        qint64 after = 0;
        for (int batch = 0; batch < kMaxBatches; ++batch) {
            QList<BookSourceRecord> rows;
            if (!repository.listSourcesForFolder(folder.folderId, after, kBatch, &rows, error)) {
                return false;
            }
            for (int i = 0; i < rows.size(); ++i) {
                books.insert(rows.at(i).bookId);
                after = rows.at(i).sourceId;
            }
            if (rows.size() < kBatch) {
                break;
            }
        }
        QVariantMap map;
        map.insert("folderId", folder.folderId);
        map.insert("path", folder.path);
        map.insert("volumeKind", folder.volumeKind);
        map.insert("available", QFileInfo(folder.path).isDir());
        map.insert("books", books.size());
        map.insert("lastScanAt", folder.lastScanAt);
        listing->folders << map;
    }

    qint64 after = 0;
    for (int batch = 0; batch < kMaxBatches; ++batch) {
        QList<BookSourceRecord> rows;
        if (!repository.listFileSources(after, kBatch, &rows, error)) {
            return false;
        }
        for (int i = 0; i < rows.size(); ++i) {
            const BookSourceRecord &row = rows.at(i);
            after = row.sourceId;
            if (listing->files.size() >= kMaxListedFiles) {
                ++listing->moreFiles;
                continue;
            }
            QVariantMap map;
            map.insert("path", row.path);
            map.insert("name", QFileInfo(row.path).fileName());
            map.insert("volumeKind", row.volumeKind);
            map.insert("available", BookSourceResolver::checkCopy(row.path, row.size) == kAvailable);
            listing->files << map;
        }
        if (rows.size() < kBatch) {
            break;
        }
    }
    return true;
}

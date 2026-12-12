#include "libraryavailability.h"

#include <QtCore/QList>

#include "booksourceresolver.h"
#include "core/librarypaths.h"
#include "libraryfolderrepository.h"

using namespace berryreader::core;

namespace {

/** Rows read per query and the most batches per folder (5,000 books, a few copies each). */
const int kBatch = 500;
const int kMaxBatches = 40;

} // namespace

LibraryAvailability::LibraryAvailability(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
    , m_fresh(false)
{
}

void LibraryAvailability::invalidate()
{
    m_cache.clear();
    m_fresh = false;
}

bool LibraryAvailability::rebuild(QString *error)
{
    m_cache.clear();
    LibraryFolderRepository repository(m_connection);
    QList<LibraryFolderRecord> folders;
    if (!repository.listFolders(&folders, error)) {
        return false;
    }
    // A copy that is there makes the book available; a book is unavailable only when none is.
    for (int f = 0; f < folders.size(); ++f) {
        qint64 after = 0;
        for (int batch = 0; batch < kMaxBatches; ++batch) {
            QList<BookSourceRecord> rows;
            if (!repository.listSourcesForFolder(folders.at(f).folderId, after, kBatch, &rows, error)) {
                return false;
            }
            for (int i = 0; i < rows.size(); ++i) {
                const BookSourceRecord &row = rows.at(i);
                const bool there = BookSourceResolver::checkCopy(folders.at(f).path + "/" + row.path,
                                                                 row.size) == kAvailable;
                m_cache[row.bookId] = m_cache.value(row.bookId, false) || there;
                after = row.sourceId;
            }
            if (rows.size() < kBatch) {
                break;
            }
        }
    }
    qint64 after = 0;
    for (int batch = 0; batch < kMaxBatches; ++batch) {
        QList<BookSourceRecord> rows;
        if (!repository.listFileSources(after, kBatch, &rows, error)) {
            return false;
        }
        for (int i = 0; i < rows.size(); ++i) {
            const BookSourceRecord &row = rows.at(i);
            const bool there = BookSourceResolver::checkCopy(row.path, row.size) == kAvailable;
            m_cache[row.bookId] = m_cache.value(row.bookId, false) || there;
            after = row.sourceId;
        }
        if (rows.size() < kBatch) {
            break;
        }
    }
    return true;
}

bool LibraryAvailability::resolve(const QStringList &bookIds, QHash<QString, bool> *available,
                                  QString *error)
{
    available->clear();
    if (!m_fresh) {
        if (!rebuild(error)) {
            m_cache.clear();
            for (int i = 0; i < bookIds.size(); ++i) {
                available->insert(bookIds.at(i), true);
            }
            return false;
        }
        m_fresh = true;
    }
    const BookSourceResolver resolver(m_paths, m_connection);
    for (int i = 0; i < bookIds.size(); ++i) {
        const QString &id = bookIds.at(i);
        QHash<QString, bool>::const_iterator known = m_cache.constFind(id);
        if (known == m_cache.constEnd()) {
            // No source row yet (a book added after the last rebuild, or an old copy): ask alone.
            QString ignored;
            const bool there = resolver.resolve(id, &ignored).available();
            m_cache.insert(id, there);
            available->insert(id, there);
        } else {
            available->insert(id, known.value());
        }
    }
    return true;
}

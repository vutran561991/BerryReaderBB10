#include "libraryworker.h"

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

#include <string>

#include "bookdeleter.h"
#include "bookrepository.h"
#include "booksourceresolver.h"
#include "core/librarypolicy.h"
#include "libraryrepository.h"
#include "librarysourcelist.h"
#include "preferencerepository.h"

using namespace berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/**
 * The map of one book as the list and the details both carry it. Only the cover path travels to
 * the UI thread: the image itself is loaded by the ImageView of a visible row, so no cover is
 * ever held here or in the model.
 */
QVariantMap itemRow(const StoragePaths &paths, const LibraryItem &item, bool available)
{
    const QString thumbnail = paths.thumbnailFile(item.id);
    const QFileInfo thumbnailInfo(thumbnail);
    const bool hasThumbnail = !thumbnail.isEmpty() && thumbnailInfo.isFile();
    QVariantMap map;
    map.insert("id", item.id);
    map.insert("title", item.title);
    map.insert("author", item.author);
    map.insert("state", item.state);
    map.insert("stateError", item.stateError);
    map.insert("progress", item.progress);
    map.insert("available", available);
    map.insert("cover", hasThumbnail ? thumbnail : QString());
    // Not shown: it makes a row whose cover file was replaced differ from the one in
    // the model, so the list announces that row again.
    map.insert("coverStamp", hasThumbnail ? thumbnailInfo.lastModified().toTime_t() : 0u);
    return map;
}

} // namespace

LibraryWorker::LibraryWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
    , m_database("library")
    , m_availability(m_paths, QLatin1String("library"))
{
}

bool LibraryWorker::ensureDatabase(QString *error)
{
    return m_database.isOpen() || m_database.open(m_paths.databaseFile(), error);
}

void LibraryWorker::load(bool readPreferences, const QString &sort, const QString &search,
                         const QString &filter)
{
    QString error;
    QString sortName = sort;
    QString viewName = fromUtf8(libraryViewName(kViewGrid));
    if (!ensureDatabase(&error)) {
        qWarning() << "[library] cannot open the database:" << error;
        emit loaded(false, viewName, sortName, QVariantList());
        return;
    }
    if (readPreferences) {
        PreferenceRepository preferences(m_database.connectionName());
        QString value;
        if (preferences.get(fromUtf8(kPrefLibraryView), &value)) {
            viewName = fromUtf8(libraryViewName(parseLibraryView(utf8(value))));
        }
        if (preferences.get(fromUtf8(kPrefLibrarySort), &value)) {
            sortName = fromUtf8(librarySortName(parseLibrarySort(utf8(value))));
        }
    }

    QList<LibraryItem> items;
    const LibraryRepository repository(m_database.connectionName());
    if (!repository.listBooks(parseLibrarySort(utf8(sortName)),
                              fromUtf8(normaliseSearch(utf8(search))), &items, &error)) {
        qWarning() << "[library] cannot list the books:" << error;
        emit loaded(false, viewName, sortName, QVariantList());
        return;
    }

    LibraryCounts counts;
    if (repository.countStates(&counts, &error)) {
        emit countsLoaded(counts.ready, counts.queued, counts.processing, counts.paused, counts.failed);
    } else {
        qWarning() << "[library] cannot count the books:" << error;
    }

    QStringList ids;
    for (int i = 0; i < items.size(); ++i) {
        ids << items.at(i).id;
    }
    QHash<QString, bool> availability;
    if (!m_availability.resolve(ids, &availability, &error)) {
        qWarning() << "[library] availability not read:" << error;
    }

    const LibraryFilter shown = parseLibraryFilter(utf8(filter));
    QVariantList result;
    for (int i = 0; i < items.size(); ++i) {
        const bool available = availability.value(items.at(i).id, true);
        if (!libraryFilterMatches(shown, libraryDisplayState(utf8(items.at(i).state), available))) {
            continue;
        }
        result << itemRow(m_paths, items.at(i), available);
    }
    emit loaded(true, viewName, sortName, result);
}

void LibraryWorker::invalidateAvailability()
{
    m_availability.invalidate();
}

void LibraryWorker::loadSources()
{
    QString error;
    LibrarySourceListing listing;
    if (!ensureDatabase(&error) ||
        !LibrarySourceList::read(m_database.connectionName(), &listing, &error)) {
        qWarning() << "[library] sources not read:" << error;
        emit sourcesLoaded(false, QVariantList(), QVariantList(), 0);
        return;
    }
    emit sourcesLoaded(true, listing.folders, listing.files, listing.moreFiles);
}

void LibraryWorker::savePreference(const QString &key, const QString &value)
{
    QString error;
    if (!ensureDatabase(&error)) {
        qWarning() << "[library] preference not saved, no database:" << error;
        return;
    }
    // PreferenceRepository logs a failed write itself.
    PreferenceRepository(m_database.connectionName()).set(key, value);
}

bool LibraryWorker::removeBook(const StoragePaths &paths, const QString &connectionName,
                               const QString &bookId, QString *error, DeleteFlow flow,
                               bool *refusedBecauseOpen)
{
    const BookDeleteOutcome outcome = BookDeleter::remove(paths, connectionName, bookId, flow);
    if (refusedBecauseOpen) {
        *refusedBecauseOpen = outcome.status == kBookDeleteIsOpen;
    }
    if (outcome.status == kBookDeleted) {
        return true;
    }
    if (error) {
        switch (outcome.status) {
        case kBookDeleteNoBook: *error = "no such book"; break;
        case kBookDeleteIsOpen: *error = "the book is open in the reader"; break;
        case kBookDeleteJobStuck: *error = "the book is being processed and did not stop in time"; break;
        default: *error = outcome.error; break;
        }
    }
    return false;
}

void LibraryWorker::deleteBook(const QString &bookId)
{
    QString error;
    bool open = false;
    bool ok = ensureDatabase(&error) && removeBook(m_paths, m_database.connectionName(), bookId,
                                                   &error, kDeleteKeepFile, &open);
    if (!ok) {
        qWarning() << "[library] cannot delete a book:" << error;
    }
    emit bookDeleted(bookId, ok, open);
}

void LibraryWorker::deleteBookWithFile(const QString &bookId)
{
    QString error;
    bool open = false;
    bool ok = ensureDatabase(&error) && removeBook(m_paths, m_database.connectionName(), bookId,
                                                   &error, kDeleteWithFile, &open);
    if (!ok) {
        qWarning() << "[library] cannot delete a book with its file:" << error;
    }
    emit bookDeleted(bookId, ok, open);
}

void LibraryWorker::deleteMissingBook(const QString &bookId)
{
    QString error;
    bool open = false;
    bool ok = ensureDatabase(&error) && removeBook(m_paths, m_database.connectionName(), bookId,
                                                   &error, kDeleteMissingFile, &open);
    if (!ok) {
        qWarning() << "[library] cannot delete a book whose file is missing:" << error;
    }
    emit bookDeleted(bookId, ok, open);
}

QVariantMap LibraryWorker::checkFiles(const StoragePaths &paths, const QString &connectionName,
                                      const QString &bookId, const QString &activeGeneration)
{
    // The book file is found by the resolver (folder, file or legacy source), never by a path here.
    const ResolvedSource source = BookSourceResolver(paths, connectionName).resolve(bookId);
    const bool sourcePresent = source.available();
    bool contentPresent = false;
    if (!activeGeneration.isEmpty()) {
        const QString generationDir = paths.optimizedGenerationDirectory(bookId, activeGeneration);
        // manifest.json is the file BbifStore::open reads first; without it the generation is unusable.
        contentPresent = !generationDir.isEmpty() &&
                         QFileInfo(generationDir + QLatin1String("/manifest.json")).isFile();
    }
    QVariantMap result;
    result.insert("sourcePresent", sourcePresent);
    result.insert("originalPresent", sourcePresent);   // the name the UI still reads
    result.insert("contentPresent", contentPresent);
    result.insert("available", sourcePresent);
    // For the location line of page 20. A source whose file is gone has no chosen copy, so
    // volumeKind is empty then and the page shows the file name only.
    result.insert("legacy", source.legacy);
    result.insert("volumeKind", source.volumeKind);
    return result;
}

bool LibraryWorker::readDetails(const StoragePaths &paths, const QString &connectionName,
                                const QString &bookId, QVariantMap *row, bool *found,
                                QString *error)
{
    *found = false;
    LibraryItem item;
    bool itemFound = false;
    if (!LibraryRepository(connectionName).findItem(bookId, &itemFound, &item, error)) {
        return false;
    }
    if (!itemFound) {
        return true;
    }
    BookRecord record;
    bool recordFound = false;
    if (!BookRepository(connectionName).findById(bookId, &recordFound, &record, error)) {
        return false;
    }
    if (!recordFound) {   // deleted between the two reads
        return true;
    }
    // One book: the resolver is cheap here (no list to walk). One call gives availability, the
    // legacy flag and the volume of the chosen copy. A source row whose file is gone has no chosen
    // copy, so volumeKind is empty then (the page hides the location rather than guess).
    const ResolvedSource source = BookSourceResolver(paths, connectionName).resolve(bookId);
    QVariantMap map = itemRow(paths, item, source.available());
    map.insert("legacy", source.legacy);
    map.insert("volumeKind", source.volumeKind);
    map.insert("format", record.format);
    map.insert("fileSize", record.fileSize);
    map.insert("language", record.language);
    map.insert("originalName", record.originalName);
    *row = map;
    *found = true;
    return true;
}

void LibraryWorker::loadDetails(const QString &bookId, int requestId)
{
    QString error;
    QVariantMap row;
    bool found = false;
    QVariantMap reply;
    reply.insert("bookId", bookId);
    reply.insert("requestId", requestId);
    if (!ensureDatabase(&error) ||
        !readDetails(m_paths, m_database.connectionName(), bookId, &row, &found, &error)) {
        qWarning() << "[library] details not read:" << error;
        reply.insert("removed", false);
        emit detailsLoaded(bookId, requestId, false, reply);
        return;
    }
    if (!found) {   // the book is gone (deleted meanwhile): not a failure of the database
        reply.insert("removed", true);
        emit detailsLoaded(bookId, requestId, false, reply);
        return;
    }
    reply.insert("removed", false);
    reply.insert("row", row);
    emit detailsLoaded(bookId, requestId, true, reply);
}

void LibraryWorker::checkAvailability(const QString &bookId)
{
    QString error;
    BookRecord record;
    bool found = false;
    QVariantMap result;
    if (ensureDatabase(&error) &&
        BookRepository(m_database.connectionName()).findById(bookId, &found, &record, &error) &&
        found) {
        result = checkFiles(m_paths, m_database.connectionName(), bookId, record.activeGeneration);
        result.insert("originalName", record.originalName);
        result.insert("known", true);
    } else {
        qWarning() << "[library] availability not checked:" << error;
        result.insert("sourcePresent", false);
        result.insert("originalPresent", false);
        result.insert("contentPresent", false);
        result.insert("available", false);
        result.insert("originalName", QString());
        result.insert("known", false);
    }
    emit availabilityChecked(bookId, result);
}

void LibraryWorker::shutdown()
{
    m_database.close();
}

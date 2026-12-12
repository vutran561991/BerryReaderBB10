#include "librarymodel.h"

#include <bb/cascades/DataModelChangeType>
#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QUrl>

#include <string>
#include <vector>

#include "core/availability.h"
#include "core/bytesize.h"
#include "core/librarypolicy.h"
#include "importtext.h"
#include "libraryworker.h"

using namespace berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromUtf8(const char *text)
{
    return QString::fromUtf8(text);
}

QVariantList rowPath(int row)
{
    QVariantList path;
    path << row;
    return path;
}

std::vector<std::string> idsOf(const QList<QVariantMap> &items)
{
    std::vector<std::string> ids;
    for (int i = 0; i < items.size(); ++i) {
        ids.push_back(utf8(items.at(i).value("id").toString()));
    }
    return ids;
}

} // namespace

LibraryModel::LibraryModel(const QString &storageRoot, QObject *parent)
    : bb::cascades::DataModel(parent)
    , m_worker(new LibraryWorker(storageRoot))
    , m_sort(fromUtf8(librarySortName(kSortRecent)))
    , m_filter(fromUtf8(libraryFilterName(kFilterAll)))
    , m_activePercent(0)
    , m_activePaused(false)
    , m_readyCount(0)
    , m_totalCount(0)
    , m_pendingCount(0)
    , m_failedCount(0)
    , m_grid(true)
    , m_preferencesRead(false)
    , m_requestReadPrefs(false)
    , m_userChose(false)
    , m_loadInFlight(false)
    , m_reloadPending(false)
    , m_loaded(false)
    , m_loadFailed(false)
{
    m_worker->moveToThread(&m_thread);
    // Different thread affinity, so these connections are queued.
    connect(m_worker, SIGNAL(loaded(bool, QString, QString, QVariantList)),
            this, SLOT(onLoaded(bool, QString, QString, QVariantList)));
    connect(m_worker, SIGNAL(countsLoaded(int, int, int, int, int)),
            this, SLOT(onCountsLoaded(int, int, int, int, int)));
    connect(m_worker, SIGNAL(sourcesLoaded(bool, QVariantList, QVariantList, int)),
            this, SLOT(onSourcesLoaded(bool, QVariantList, QVariantList, int)));
    connect(m_worker, SIGNAL(bookDeleted(QString, bool, bool)), this, SLOT(onBookDeleted(QString, bool, bool)));
    connect(m_worker, SIGNAL(detailsLoaded(QString, int, bool, QVariantMap)),
            this, SLOT(onDetailsLoaded(QString, int, bool, QVariantMap)));
    connect(m_worker, SIGNAL(availabilityChecked(QString, QVariantMap)),
            this, SLOT(onAvailabilityChecked(QString, QVariantMap)));
    m_thread.start(QThread::LowPriority);
    refresh();
}

LibraryModel::~LibraryModel()
{
    // Runs after every request queued before it, then the thread can end.
    QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
}

int LibraryModel::childCount(const QVariantList &indexPath)
{
    return indexPath.isEmpty() ? m_items.size() : 0;
}

bool LibraryModel::hasChildren(const QVariantList &indexPath)
{
    return indexPath.isEmpty() && !m_items.isEmpty();
}

QString LibraryModel::itemType(const QVariantList &indexPath)
{
    Q_UNUSED(indexPath);
    return m_grid ? QString::fromLatin1("grid") : QString::fromLatin1("list");
}

QVariant LibraryModel::data(const QVariantList &indexPath)
{
    if (indexPath.size() != 1) {
        return QVariant();
    }
    const int row = indexPath.at(0).toInt();
    if (row < 0 || row >= m_items.size()) {
        return QVariant();
    }
    return decorate(m_items.at(row));
}

QVariantMap LibraryModel::decorate(const QVariantMap &raw) const
{
    // Texts are translated here, not stored, so a change of the language shows at once.
    const QString id = raw.value("id").toString();
    QString state = raw.value("state").toString();
    const int progress = raw.value("progress", -1).toInt();
    const bool available = raw.value("available", true).toBool();

    // The queue is the authority on the book it is building right now: its row in the database may
    // still say QUEUED (the list is read about twice a second at most) and carries no percent.
    const bool active = !id.isEmpty() && id == m_activeId;
    int buildPercent = -1;
    if (active && (state == QLatin1String("QUEUED") || state == QLatin1String("PROCESSING") ||
                   state == QLatin1String("PAUSED"))) {
        state = m_activePaused ? QLatin1String("PAUSED") : QLatin1String("PROCESSING");
        buildPercent = m_activePercent;
    }
    const DisplayState display = libraryDisplayState(utf8(state), available);

    QString status;
    // Short status for the grid caption: one line, no failure reason (that stays in statusText).
    QString shortStatus;
    QString tapText;
    switch (display) {
    case kDisplayReady:
        status = progress >= 1 ? tr("%1% read").arg(progress) : tr("Ready to read");
        shortStatus = progress >= 1 ? tr("%1%").arg(progress) : tr("New");
        break;
    case kDisplayQueued:
        status = tr("Waiting in the queue");
        shortStatus = tr("Queued");
        tapText = tr("This book is waiting in the queue. It opens when it is ready.");
        break;
    case kDisplayProcessing:
        status = buildPercent >= 0 ? tr("Preparing... %1%").arg(buildPercent) : tr("Preparing...");
        // tr() reads its source text as Latin-1 (no codec is set), so the middle dot is the escape \xb7 below.
        shortStatus = buildPercent >= 0 ? tr("Preparing \xb7 %1%").arg(buildPercent) : tr("Preparing");
        tapText = tr("This book is being prepared. It opens when it is ready.");
        break;
    case kDisplayPaused:
        status = tr("Paused");
        shortStatus = status;
        tapText = tr("Preparing is paused. It continues when you resume it or open the app again.");
        break;
    case kDisplayFailed: {
        QString reason = ImportText::stateErrorText(raw.value("stateError").toString());
        if (reason.isEmpty()) {
            reason = tr("The import failed.");
        }
        status = tr("Failed: %1").arg(reason);
        shortStatus = tr("Failed");
        tapText = tr("%1 Press and hold the book and choose Retry.").arg(status);
        break;
    }
    case kDisplayNotAvailable:
        status = tr("Not available");
        shortStatus = status;
        break;
    }
    // Tag in the top-right corner of a ready cover in the grid (the list row keeps shortStatus).
    QString cornerTag;
    switch (libraryCornerTag(display, progress)) {
    case kCornerNew: cornerTag = tr("New"); break;
    case kCornerPercent: cornerTag = tr("%1%").arg(progress); break;
    case kCornerFinished: cornerTag = tr("Finished"); break;
    case kCornerNone: break;
    }
    const QString title = raw.value("title").toString();
    const QString cover = raw.value("cover").toString();
    const TapAction tap = tapActionFor(display);

    QVariantMap map;
    map.insert("id", id);
    map.insert("title", title.isEmpty() ? tr("(untitled)") : title);
    map.insert("author", raw.value("author"));
    map.insert("state", state);
    map.insert("display", fromUtf8(libraryDisplayName(display)));
    map.insert("ready", display == kDisplayReady);
    map.insert("grey", libraryDisplayIsGrey(display));
    map.insert("spinner", libraryDisplayHasSpinner(display));
    map.insert("buildPercent", buildPercent);
    map.insert("available", available);
    map.insert("canRebuild", display == kDisplayReady);
    map.insert("canRetry", display == kDisplayFailed);
    map.insert("tap", QString::fromLatin1(tap == kTapOpen ? "open" : (tap == kTapAskDelete ? "askDelete" : "message")));
    map.insert("tapText", tapText);
    map.insert("statusText", status);
    map.insert("shortStatus", shortStatus);
    map.insert("cornerTag", cornerTag);
    map.insert("statusAlert", display == kDisplayFailed || display == kDisplayNotAvailable);
    map.insert("progress", progress);
    map.insert("cover", cover.isEmpty() ? QString() : QUrl::fromLocalFile(cover).toString());
    return map;
}

bool LibraryModel::gridView() const
{
    return m_grid;
}

int LibraryModel::columns() const
{
    return kLibraryGridMinColumns;
}

int LibraryModel::columnsForWidth(int widthPx) const
{
    return libraryGridColumns(widthPx);
}

QString LibraryModel::sort() const
{
    return m_sort;
}

int LibraryModel::count() const
{
    return m_items.size();
}

bool LibraryModel::loaded() const
{
    return m_loaded;
}

bool LibraryModel::loadFailed() const
{
    return m_loadFailed;
}

bool LibraryModel::searching() const
{
    return !m_search.isEmpty();
}

QString LibraryModel::filter() const { return m_filter; }
int LibraryModel::readyCount() const { return m_readyCount; }
int LibraryModel::totalCount() const { return m_totalCount; }
int LibraryModel::pendingCount() const { return m_pendingCount; }
int LibraryModel::failedCount() const { return m_failedCount; }

void LibraryModel::refresh()
{
    startLoad();
}

void LibraryModel::setSearch(const QString &text)
{
    // Compare the cleaned text, so a trailing space does not run the same query again.
    const QString cleaned = QString::fromUtf8(normaliseSearch(utf8(text)).c_str());
    if (cleaned == m_search) {
        return;
    }
    m_search = cleaned;
    emit stateChanged();
    startLoad();
}

void LibraryModel::setSort(const QString &name)
{
    const QString normalised = fromUtf8(librarySortName(parseLibrarySort(utf8(name))));
    if (normalised == m_sort) {
        return;
    }
    m_sort = normalised;
    m_userChose = true;
    emit sortChanged();
    QMetaObject::invokeMethod(m_worker, "savePreference", Qt::QueuedConnection,
                              Q_ARG(QString, fromUtf8(kPrefLibrarySort)), Q_ARG(QString, m_sort));
    startLoad();
}

void LibraryModel::setFilter(const QString &name)
{
    const QString normalised = fromUtf8(libraryFilterName(parseLibraryFilter(utf8(name))));
    if (normalised == m_filter) {
        return;
    }
    m_filter = normalised;
    emit filterChanged();
    startLoad();
}

void LibraryModel::recheckAvailability()
{
    QMetaObject::invokeMethod(m_worker, "invalidateAvailability", Qt::QueuedConnection);
    startLoad();
}

void LibraryModel::setActiveJob(const QString &bookId, int percent, bool paused)
{
    const QString previous = m_activeId;
    if (previous == bookId && percent == m_activePercent && paused == m_activePaused) {
        return;
    }
    m_activeId = bookId;
    m_activePercent = percent;
    m_activePaused = paused;
    if (previous != bookId) {
        announceRow(previous);   // the book that is no longer being built
    }
    announceRow(bookId);
}

void LibraryModel::announceRow(const QString &bookId)
{
    if (bookId.isEmpty()) {
        return;
    }
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).value("id").toString() == bookId) {
            emit itemUpdated(rowPath(i));
            return;
        }
    }
}

void LibraryModel::setGridView(bool grid)
{
    if (grid == m_grid) {
        return;
    }
    m_grid = grid;
    m_userChose = true;
    emit viewChanged();
    // The item type changed for every row, so the ListView must create its items again.
    emit itemsChanged(bb::cascades::DataModelChangeType::Init);
    QMetaObject::invokeMethod(m_worker, "savePreference", Qt::QueuedConnection,
                              Q_ARG(QString, fromUtf8(kPrefLibraryView)),
                              Q_ARG(QString, fromUtf8(libraryViewName(grid ? kViewGrid : kViewList))));
}

void LibraryModel::deleteBook(const QString &bookId)
{
    QMetaObject::invokeMethod(m_worker, "deleteBook", Qt::QueuedConnection,
                              Q_ARG(QString, bookId));
}

void LibraryModel::deleteBookWithFile(const QString &bookId)
{
    QMetaObject::invokeMethod(m_worker, "deleteBookWithFile", Qt::QueuedConnection,
                              Q_ARG(QString, bookId));
}

void LibraryModel::deleteMissingBook(const QString &bookId)
{
    QMetaObject::invokeMethod(m_worker, "deleteMissingBook", Qt::QueuedConnection,
                              Q_ARG(QString, bookId));
}

void LibraryModel::requestSources()
{
    QMetaObject::invokeMethod(m_worker, "loadSources", Qt::QueuedConnection);
}

void LibraryModel::requestDetails(const QString &bookId, int requestId)
{
    QMetaObject::invokeMethod(m_worker, "loadDetails", Qt::QueuedConnection,
                              Q_ARG(QString, bookId), Q_ARG(int, requestId));
}

void LibraryModel::checkAvailability(const QString &bookId)
{
    QMetaObject::invokeMethod(m_worker, "checkAvailability", Qt::QueuedConnection,
                              Q_ARG(QString, bookId));
}

void LibraryModel::startLoad()
{
    if (m_loadInFlight) {
        m_reloadPending = true;   // run once more, with the latest search and sort
        return;
    }
    m_loadInFlight = true;
    m_requestReadPrefs = !m_preferencesRead;
    QMetaObject::invokeMethod(m_worker, "load", Qt::QueuedConnection,
                              Q_ARG(bool, m_requestReadPrefs), Q_ARG(QString, m_sort),
                              Q_ARG(QString, m_search), Q_ARG(QString, m_filter));
}

void LibraryModel::onLoaded(bool ok, const QString &view, const QString &sort,
                            const QVariantList &items)
{
    m_loadInFlight = false;
    if (ok && m_requestReadPrefs) {
        m_preferencesRead = true;
        // The stored choices apply unless the user already chose while the first load ran.
        if (!m_userChose) {
            const bool grid = view != QLatin1String("list");
            if (sort != m_sort) {
                m_sort = sort;
                emit sortChanged();
                m_reloadPending = true;   // the list came back in the default order
            }
            if (grid != m_grid) {
                m_grid = grid;
                emit viewChanged();
                emit itemsChanged(bb::cascades::DataModelChangeType::Init);
            }
        }
    }
    const bool wasLoaded = m_loaded;
    const bool wasFailed = m_loadFailed;
    m_loaded = true;
    m_loadFailed = !ok;
    if (ok) {
        applyItems(items);
    }
    if (wasLoaded != m_loaded || wasFailed != m_loadFailed) {
        emit stateChanged();
    }
    if (m_reloadPending) {
        m_reloadPending = false;
        startLoad();
    }
}

void LibraryModel::onCountsLoaded(int ready, int queued, int processing, int paused, int failed)
{
    const int pending = queued + processing + paused;
    const int total = ready + pending + failed;
    if (ready == m_readyCount && total == m_totalCount && pending == m_pendingCount &&
        failed == m_failedCount) {
        return;
    }
    m_readyCount = ready;
    m_totalCount = total;
    m_pendingCount = pending;
    m_failedCount = failed;
    emit countsChanged();
}

QString LibraryModel::volumeText(const QString &volumeKind)
{
    return volumeKind == QLatin1String("sd") ? tr("SD card") : tr("Device storage");
}

QString LibraryModel::locationText(bool legacy, const QString &volumeKind)
{
    // "App storage" only for the old library/<id>/original/ copy; a book used in place shows its
    // volume; an unknown volume gives an empty text so the page hides the line.
    if (legacy) {
        return tr("App storage");
    }
    return volumeKind.isEmpty() ? QString() : volumeText(volumeKind);
}

void LibraryModel::onSourcesLoaded(bool ok, const QVariantList &folders, const QVariantList &files,
                                   int moreFiles)
{
    QVariantList shownFolders;
    QVariantList shownFiles;
    for (int i = 0; i < folders.size(); ++i) {
        QVariantMap map = folders.at(i).toMap();
        const int books = map.value("books").toInt();
        QString text = books == 1 ? tr("1 book") : tr("%1 books").arg(books);
        if (!map.value("available").toBool()) {
            text = tr("Not available") + QLatin1String(" ") + QString(QChar(0x00B7)) + QLatin1String(" ") + text;
        }
        map.insert("volumeText", volumeText(map.value("volumeKind").toString()));
        map.insert("statusText", text);
        shownFolders << map;
    }
    for (int i = 0; i < files.size(); ++i) {
        QVariantMap map = files.at(i).toMap();
        map.insert("volumeText", volumeText(map.value("volumeKind").toString()));
        map.insert("statusText", map.value("available").toBool() ? tr("In place") : tr("Not available"));
        shownFiles << map;
    }
    emit sourcesLoaded(ok, shownFolders, shownFiles, moreFiles);
}

void LibraryModel::applyItems(const QVariantList &items)
{
    QList<QVariantMap> fresh;
    for (int i = 0; i < items.size(); ++i) {
        fresh << items.at(i).toMap();
    }
    const int oldCount = m_items.size();

    int removedRow = -1;
    const LibraryChange change = classifyLibraryChange(idsOf(m_items), idsOf(fresh), &removedRow);
    if (change == kChangeReset) {
        m_items = fresh;
        emit itemsChanged(bb::cascades::DataModelChangeType::Init);
    } else {
        if (change == kChangeRemoved) {
            m_items.removeAt(removedRow);
            emit itemRemoved(rowPath(removedRow));
        }
        // Same books in the same order: announce only the rows whose data changed.
        for (int i = 0; i < fresh.size(); ++i) {
            if (m_items.at(i) != fresh.at(i)) {
                m_items[i] = fresh.at(i);
                emit itemUpdated(rowPath(i));
            }
        }
    }
    if (m_items.size() != oldCount) {
        emit countChanged();
    }
}

void LibraryModel::onDetailsLoaded(const QString &bookId, int requestId, bool ok,
                                   const QVariantMap &reply)
{
    // Independent of m_items: the worker read the whole row by ID, so a book that the filter or
    // the search hides still has complete details. decorate() is the one place that turns a row
    // into title, status text and ready, exactly as the list shows it.
    QVariantMap result;
    result.insert("bookId", bookId);
    result.insert("requestId", requestId);
    result.insert("removed", reply.value("removed", false));
    if (ok) {
        const QVariantMap raw = reply.value("row").toMap();
        const QVariantMap row = decorate(raw);
        result.insert("title", row.value("title"));
        result.insert("author", row.value("author"));
        result.insert("cover", row.value("cover").toString());
        result.insert("progress", row.value("progress", -1));
        result.insert("statusText", row.value("statusText"));
        result.insert("ready", row.value("ready", false));
        result.insert("formatText", raw.value("format").toString().toUpper());
        result.insert("sizeText", sizeText(raw.value("fileSize").toLongLong()));
        result.insert("language", raw.value("language"));
        result.insert("originalName", raw.value("originalName"));
        result.insert("locationText", locationText(raw.value("legacy").toBool(),
                                                   raw.value("volumeKind").toString()));
    }
    emit detailsLoaded(ok, result);
}

void LibraryModel::onAvailabilityChecked(const QString &bookId, const QVariantMap &result)
{
    QVariantMap copy = result;
    copy.insert("bookId", bookId);
    // Same rule as the details answer; the keys are absent when the book could not be read.
    copy.insert("locationText", locationText(copy.value("legacy").toBool(),
                                             copy.value("volumeKind").toString()));
    emit availabilityChecked(copy);
}

QString LibraryModel::sizeText(qint64 bytes)
{
    if (bytes <= 0) {
        return QString();
    }
    const ByteSizeParts parts = byteSizeParts(static_cast<unsigned long long>(bytes));
    const qulonglong whole = static_cast<qulonglong>(parts.whole);
    switch (parts.unit) {
    case kByteUnitB:
        return tr("%1 B").arg(whole);
    case kByteUnitKB:
        return tr("%1 KB").arg(whole);
    case kByteUnitMB:
        return tr("%1.%2 MB").arg(whole).arg(parts.tenths);
    case kByteUnitGB:
        break;
    }
    return tr("%1.%2 GB").arg(whole).arg(parts.tenths);
}

void LibraryModel::onBookDeleted(const QString &bookId, bool ok, bool bookOpen)
{
    qDebug() << "[library] delete finished ok=" << ok << "open=" << bookOpen << "id=" << bookId.left(8);
    emit deleteFinished(ok, bookOpen);
    refresh();   // also after a failure, so the list shows what is really stored
}

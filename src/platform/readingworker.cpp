#include "readingworker.h"

#include <QtCore/QDebug>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include <string>

#include "bbifintegrity.h"
#include "bbifstore.h"
#include "bookmarkrepository.h"
#include "booksourceresolver.h"
#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/bookmarks.h"
#include "core/readingplan.h"
#include "core/tocview.h"
#include "readingrepository.h"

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

QVariantMap failure(ReadingError error)
{
    QVariantMap info;
    info.insert("error", static_cast<int>(error));
    return info;
}

} // namespace

ReadingWorker::ReadingWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
    , m_database("reading")
{
}

bool ReadingWorker::ensureDatabase(QString *error)
{
    return m_database.isOpen() || m_database.open(m_paths.databaseFile(), error);
}

void ReadingWorker::openBook(int token, const QString &bookId)
{
    QString error;
    if (!ensureDatabase(&error)) {
        qWarning() << "[reading] cannot open the database:" << error;
        emit bookOpened(token, failure(kReadingDatabase));
        return;
    }
    ReadingRepository repository(m_database.connectionName());
    ReadingBook book;
    const ReadingError loaded = repository.loadBook(bookId, &book, &error);
    if (loaded != kReadingOk) {
        ReadingError refusal = loaded;
        if (loaded == kReadingNotReady) {
            const bool available =
                BookSourceResolver(m_paths, m_database.connectionName()).resolve(bookId).available();
            const bool hasGeneration = !book.activeGeneration.isEmpty() &&
                                       book.nativeFormatVersion == static_cast<int>(kBbifVersion);
            refusal = readingErrorForRefusal(book.state, available, hasGeneration);
            if (refusal == kReadingNotReady && available) {
                // READY without a current generation (a book of an older build): the queue builds it.
                QString queueError;
                if (BbifIntegrity(m_paths, m_database.connectionName())
                        .queueRebuild(bookId, "", &queueError)) {
                    refusal = kReadingBuilding;
                } else {
                    qWarning() << "[reading] cannot queue the book:" << queueError;
                }
            }
        }
        qWarning() << "[reading] cannot open" << bookId << "error" << int(refusal) << error;
        emit bookOpened(token, failure(refusal));
        return;
    }
    {
        // Availability wins over everything else; then the generation is audited (cheap, on this
        // worker thread). A corrupt generation is already queued for a rebuild by the audit.
        const ResolvedSource source =
            BookSourceResolver(m_paths, m_database.connectionName()).resolve(bookId);
        const ReadingError refusal = readingErrorForRefusal(book.state, source.available(), true);
        if (refusal != kReadingOk) {
            emit bookOpened(token, failure(refusal));
            return;
        }
        const BbifIntegrityResult audit =
            BbifIntegrity(m_paths, m_database.connectionName()).check(bookId);
        if (audit.verdict == kIntegrityCorrupt) {
            qWarning() << "[reading] generation failed the audit:" << audit.detail;
            emit bookOpened(token, failure(audit.queued ? kReadingBuilding : kReadingChapterUnreadable));
            return;
        }
        if (audit.verdict != kIntegrityTrusted) {
            qWarning() << "[reading] generation not audited:" << audit.detail;
            emit bookOpened(token, failure(kReadingChapterUnreadable));
            return;
        }
    }

    std::vector<std::string> hrefs;
    for (int i = 0; i < book.chapterHrefs.size(); ++i) {
        hrefs.push_back(utf8(book.chapterHrefs.at(i)));
    }
    int start = resolveChapterIndex(hrefs, book.hasPosition ? book.position.chapterHref
                                                            : std::string(),
                                    book.hasPosition ? book.position.spineIndex : 0);

    // The reader never builds. A book that is READY with a generation, a present file and a valid
    // generation opens; everything else is refused with a reason and, where the generation is the
    // problem, put back in the queue (BbifIntegrity::check does that itself).
    const QString gen = book.activeGeneration;
    BbifStore store(m_paths);
    if (!store.open(bookId, gen, &error)) {
        qWarning() << "[reading] BBIF store open failed:" << error;
        QString queueError;
        BbifIntegrity(m_paths, m_database.connectionName())
            .queueRebuild(bookId, "bbif_unreadable", &queueError);
        emit bookOpened(token, failure(kReadingBuilding));
        return;
    }

    bool hasBbif = false;
    BbifAnchor bbifPos;
    if (book.hasBbifPosition && fromUtf8(book.bbifPosition.generation) == gen) {
        hasBbif = true;
        bbifPos = book.bbifPosition;
        start = resolveChapterIndex(hrefs, bbifPos.chapterHref, bbifPos.spineIndex);
    } else if (book.hasPosition) {
        const unsigned long legChars = (start >= 0 && start < book.chapterCharCounts.size())
            ? static_cast<unsigned long>(book.chapterCharCounts.at(start)) : 0UL;
        const BbifRemapResult remapped = remapLegacyAnchor(
            book.position, utf8(gen), store, legChars);
        if (remapped.ok) {
            hasBbif = true;
            bbifPos = remapped.anchor;
            start = bbifPos.spineIndex;
        }
    }
    if (!repository.touchOpened(bookId, &error)) {
        qWarning() << "[reading] last_opened_at not updated:" << error;
    }
    QVariantMap info;
    info.insert("error", static_cast<int>(kReadingOk));
    info.insert("title", book.title);
    info.insert("hrefs", book.chapterHrefs);
    info.insert("startIndex", start);
    info.insert("generation", gen);
    QVariantList codepoints;
    QStringList titles;
    for (std::size_t i = 0; i < store.manifest().chapters.size(); ++i) {
        codepoints << static_cast<qulonglong>(store.manifest().chapters[i].codepoints);
        titles << fromUtf8(store.manifest().chapters[i].title);
    }
    info.insert("chapterCodepoints", codepoints);
    info.insert("chapterTitles", titles);
    info.insert("hasBbifPosition", hasBbif);
    if (hasBbif) {
        info.insert("bbifHref", fromUtf8(bbifPos.chapterHref));
        info.insert("bbifSpine", bbifPos.spineIndex);
        info.insert("bbifBlockId", static_cast<qulonglong>(bbifPos.blockId));
        info.insert("bbifCpOffset", static_cast<qulonglong>(bbifPos.codepointOffset));
        info.insert("bbifSnippet", fromUtf8(bbifPos.snippet));
        info.insert("bbifHash", fromUtf8(bbifPos.contentHash));
    }
    emit bookOpened(token, info);
}

void ReadingWorker::locateBookPosition(int token, const QString &bookId, const QString &generation,
                                      int spineIndex, qulonglong chapterCodepoint)
{
    BbifStore store(m_paths);
    QString error;
    BbifIndexRecord record;
    unsigned long inBlock = 0;
    if (spineIndex < 0 || !store.open(bookId, generation, &error) ||
        !store.reader().locateChapterOffset(static_cast<unsigned long>(spineIndex),
                                            static_cast<unsigned long>(chapterCodepoint),
                                            &record, &inBlock)) {
        qWarning() << "[reading] book position not located:" << error;
        emit bookPositionLocated(token, false, spineIndex, 0, 0);
        return;
    }
    emit bookPositionLocated(token, true, spineIndex, static_cast<qulonglong>(record.blockId),
                             static_cast<qulonglong>(inBlock));
}

void ReadingWorker::saveAnchor(const QString &bookId, const QVariantMap &anchorData)
{
    QString error;
    if (!ensureDatabase(&error)) {
        qWarning() << "[reading] position not saved, no database:" << error;
        return;
    }
    const QString chapterHref = anchorData.value("chapterHref").toString();
    const int spineIndex = anchorData.value("spineIndex").toInt();
    const int charOffset = anchorData.value("charOffset").toInt();
    const QString snippet = anchorData.value("snippet").toString();
    const QString contentVersion = anchorData.value("contentVersion").toString();
    const QString fontConfigKey = anchorData.value("fontConfigKey").toString();
    const QString bbifGeneration = anchorData.value("bbifGeneration").toString();
    const unsigned long blockId = static_cast<unsigned long>(anchorData.value("blockId").toULongLong());
    const unsigned long codepointOffset =
        static_cast<unsigned long>(anchorData.value("codepointOffset").toULongLong());
    const QString contentHash = anchorData.value("contentHash").toString();

    ReadingRepository repository(m_database.connectionName());
    const Anchor anchor = makeAnchor(utf8(chapterHref), spineIndex, charOffset, utf8(snippet),
                                     utf8(contentVersion));
    BbifAnchor bbif;
    const BbifAnchor *bbifPtr = 0;
    if (!bbifGeneration.isEmpty()) {
        bbif = makeBbifAnchor(utf8(bbifGeneration), utf8(chapterHref), spineIndex, blockId,
                              codepointOffset, utf8(snippet), utf8(contentHash));
        bbifPtr = &bbif;
    }
    // The position row and books.progress are written in one transaction, so a failure of either
    // never leaves the two out of step (FB-19). If no transaction can be opened the writes still
    // run one by one, as before.
    QSqlDatabase db = QSqlDatabase::database(m_database.connectionName(), false);
    const bool inTransaction = db.transaction();
    if (!inTransaction) {
        qWarning() << "[reading] no transaction for the position:" << db.lastError().text();
    }
    const int bookPercent = anchorData.value("bookPercent", -1).toInt();
    bool ok = repository.saveReadingState(bookId, anchor, fontConfigKey, &error, bbifPtr);
    if (!ok) {
        qWarning() << "[reading] position not saved:" << error;
    } else if (bbifPtr && bookPercent >= 0 &&
               !repository.saveBookProgress(bookId, bookPercent, &error)) {
        qWarning() << (inTransaction
                           ? "[reading] book progress not saved, position and progress rolled back:"
                           : "[reading] book progress not saved, position kept (no transaction):")
                   << error;
        ok = !inTransaction;  // without a transaction the position row is already written
    }
    if (inTransaction) {
        if (ok && !db.commit()) {
            qWarning() << "[reading] position commit failed:" << db.lastError().text();
            ok = false;
        }
        if (!ok) {
            db.rollback();
        }
    }
}

void ReadingWorker::loadToc(int token, const QString &bookId)
{
    QString error;
    std::vector<TocRow> rows;
    std::vector<std::string> hrefs;
    std::vector<std::string> titles;
    QVariantList entries;
    if (!ensureDatabase(&error) ||
        !ReadingRepository(m_database.connectionName()).loadToc(bookId, &rows, &hrefs, &titles,
                                                                 &error)) {
        qWarning() << "[reading] table of contents not read:" << error;
        emit tocLoaded(token, entries);
        return;
    }
    const std::vector<TocItem> items = buildTocItems(rows, hrefs, titles);
    for (std::size_t i = 0; i < items.size(); ++i) {
        QVariantMap entry;
        entry.insert("title", fromUtf8(items[i].title));
        entry.insert("level", items[i].level);
        entry.insert("spineIndex", items[i].spineIndex);
        entry.insert("fragment", fromUtf8(items[i].fragment));
        entries << entry;
    }
    emit tocLoaded(token, entries);
}

void ReadingWorker::findLastBook()
{
    QString error;
    QString id;
    if (!ensureDatabase(&error) ||
        !ReadingRepository(m_database.connectionName()).findLastReadable(&id, &error)) {
        qWarning() << "[reading] cannot look for the last book:" << error;
        id.clear();
    }
    emit lastBookFound(id);
}

QVariantList ReadingWorker::readBookmarks(const QString &bookId)
{
    QVariantList entries;
    QString error;
    QList<StoredBookmark> rows;
    if (!ensureDatabase(&error) ||
        !BookmarkRepository(m_database.connectionName()).list(bookId, &rows, &error)) {
        qWarning() << "[bookmarks] list not read:" << error;
        return entries;
    }
    // The whole-book percent of a bookmark needs its chapter offset in code points, which is the
    // cumulative count of its block plus the offset in the block: read from the BBIF index of the
    // generation the bookmark was made on (headers only). One store is opened per distinct
    // generation, in turn, so the result never depends on the row order. Only SUCCESSFUL opens
    // count toward kMaxBookmarkGenerations (the rest keep -1, shown as "chapter only"), so dead
    // generations listed first do not hide a live one. Each distinct generation is tried once
    // (doneGenerations), so the attempts are bounded by the finite row list, and a generation
    // that is gone keeps -1 without stopping the others.
    static const int kMaxBookmarkGenerations = 4;
    QList<qlonglong> chapterCodepoints;
    for (int i = 0; i < rows.size(); ++i)
        chapterCodepoints << -1;
    QStringList doneGenerations;
    int openedStores = 0;
    for (int first = 0; first < rows.size() && openedStores < kMaxBookmarkGenerations; ++first) {
        if (!rows.at(first).hasBbifAnchor)
            continue;
        const QString generation = fromUtf8(rows.at(first).bbifAnchor.generation);
        if (generation.isEmpty() || doneGenerations.contains(generation))
            continue;
        doneGenerations << generation;
        BbifStore store(m_paths);
        if (!store.open(bookId, generation, &error))
            continue;
        ++openedStores;
        for (int i = first; i < rows.size(); ++i) {
            const StoredBookmark &row = rows.at(i);
            BbifIndexRecord record;
            if (row.hasBbifAnchor && fromUtf8(row.bbifAnchor.generation) == generation &&
                store.reader().readIndexRecord(row.bbifAnchor.blockId, &record) &&
                static_cast<int>(record.chapterIndex) == row.anchor.spineIndex) {
                chapterCodepoints[i] = static_cast<qlonglong>(record.cumCodepoints) +
                                       static_cast<qlonglong>(row.bbifAnchor.codepointOffset);
            }
        }
        store.close();
    }
    for (int i = 0; i < rows.size(); ++i) {
        const StoredBookmark &row = rows.at(i);
        QVariantMap entry;
        const qlonglong chapterCodepoint = chapterCodepoints.at(i);
        entry.insert("chapterCodepoint", chapterCodepoint);
        entry.insert("id", row.id);
        entry.insert("chapterHref", fromUtf8(row.anchor.chapterHref));
        entry.insert("spineIndex", row.anchor.spineIndex);
        entry.insert("chapterIndex", row.chapterIndex);
        entry.insert("chapterTitle", row.chapterTitle);
        entry.insert("offset", row.anchor.charOffset);
        entry.insert("snippet", fromUtf8(row.anchor.snippet));
        entry.insert("preview", fromUtf8(bookmarkPreview(row.anchor.snippet)));
        entry.insert("contentVersion", fromUtf8(row.anchor.contentVersion));
        entry.insert("createdAt", row.createdAt);
        entry.insert("hasBbifAnchor", row.hasBbifAnchor);
        if (row.hasBbifAnchor) {
            entry.insert("bbifGeneration", fromUtf8(row.bbifAnchor.generation));
            entry.insert("blockId", static_cast<qulonglong>(row.bbifAnchor.blockId));
            entry.insert("codepointOffset", static_cast<qulonglong>(row.bbifAnchor.codepointOffset));
            entry.insert("contentHash", fromUtf8(row.bbifAnchor.contentHash));
        }
        entries << entry;
    }
    return entries;
}

void ReadingWorker::loadBookmarks(int token, const QString &bookId)
{
    emit bookmarksLoaded(token, readBookmarks(bookId));
}

void ReadingWorker::addBookmark(int token, const QString &bookId, const QVariantMap &anchorData)
{
    const QString chapterHref = anchorData.value("chapterHref").toString();
    const int spineIndex = anchorData.value("spineIndex").toInt();
    const int charOffset = anchorData.value("charOffset").toInt();
    const QString snippet = anchorData.value("snippet").toString();
    const QString contentVersion = anchorData.value("contentVersion").toString();
    const QString fontConfigKey = anchorData.value("fontConfigKey").toString();
    const QString bbifGeneration = anchorData.value("bbifGeneration").toString();
    const unsigned long blockId = static_cast<unsigned long>(anchorData.value("blockId").toULongLong());
    const unsigned long codepointOffset =
        static_cast<unsigned long>(anchorData.value("codepointOffset").toULongLong());
    const QString contentHash = anchorData.value("contentHash").toString();

    QString error;
    QList<StoredBookmark> rows;
    BookmarkAddResult result = kBookmarkFailed;
    const Anchor anchor = makeAnchor(utf8(chapterHref), spineIndex, charOffset, utf8(snippet),
                                     utf8(contentVersion));
    BbifAnchor bbif;
    const BbifAnchor *bbifPtr = 0;
    if (!bbifGeneration.isEmpty()) {
        bbif = makeBbifAnchor(utf8(bbifGeneration), utf8(chapterHref), spineIndex, blockId,
                              codepointOffset, utf8(snippet), utf8(contentHash));
        bbifPtr = &bbif;
    }
    if (ensureDatabase(&error) &&
        BookmarkRepository(m_database.connectionName()).list(bookId, &rows, &error)) {
        std::vector<Anchor> existing;
        for (int i = 0; i < rows.size(); ++i) {
            existing.push_back(rows.at(i).anchor);
        }
        result = decideBookmarkAdd(existing, anchor);
        if (result == kBookmarkAdded &&
            !BookmarkRepository(m_database.connectionName()).insert(bookId, anchor, fontConfigKey,
                                                                    0, &error, bbifPtr)) {
            result = kBookmarkFailed;
        }
    }
    if (result == kBookmarkFailed) {
        qWarning() << "[bookmarks] not stored:" << error;
    } else {
        qDebug() << "[bookmarks] add" << bookmarkAddResultName(result) << "chapter" << spineIndex
                 << "offset" << anchor.charOffset;
    }
    emit bookmarkAdded(token, static_cast<int>(result));
    emit bookmarksLoaded(token, readBookmarks(bookId));
}

void ReadingWorker::removeBookmark(int token, const QString &bookId, int bookmarkId)
{
    QString error;
    if (!ensureDatabase(&error) ||
        !BookmarkRepository(m_database.connectionName()).remove(bookId, bookmarkId, &error)) {
        qWarning() << "[bookmarks] not removed:" << error;
    }
    emit bookmarksLoaded(token, readBookmarks(bookId));
}

void ReadingWorker::shutdown()
{
    m_database.close();
}

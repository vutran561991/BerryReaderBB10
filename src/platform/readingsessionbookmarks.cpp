// The bookmark part of ReadingSession: add, list, open and remove bookmarks of
// the open book. Split from readingsession.cpp to keep each file to one concern. Every
// SQLite access runs on the session's worker thread (ReadingWorker, BookmarkRepository).
#include "readingsession.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QVariant>

#include <string>
#include <vector>

#include "core/bookmarks.h"
#include "core/readingplan.h"
#include "ireaderviewport.h"
#include "readingworker.h"

namespace core = berryreader::core;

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

} // namespace

void ReadingSession::connectBookmarks()
{
    // Different thread affinity, so these connections are queued.
    connect(m_worker, SIGNAL(bookmarksLoaded(int, QVariantList)),
            this, SLOT(onBookmarksLoaded(int, QVariantList)));
    connect(m_worker, SIGNAL(bookmarkAdded(int, int)), this, SLOT(onBookmarkAdded(int, int)));
}

void ReadingSession::addBookmark()
{
    // Until the page on screen is ready the viewport's anchor still points at the previous place,
    // e.g. the chapter's top before a table-of-contents jump to a fragment: refuse rather than
    // store the wrong position.
    if (m_active && (!m_viewportObj || !m_viewport || !m_viewport->pageReady())) {
        emit bookmarkAdded(false, tr("The page is still loading. Try again in a moment."));
        return;
    }
    core::Anchor anchor;
    if (!currentBookAnchor(&anchor)) {
        emit bookmarkAdded(false, tr("There is no reading position to bookmark yet."));
        return;
    }
    const bool hasBbif = m_viewport->hasBbifAnchor();
    const core::BbifAnchor bbif = hasBbif ? m_viewport->currentBbifAnchor() : core::BbifAnchor();
    QVariantMap payload;
    payload.insert("chapterHref", fromUtf8(anchor.chapterHref));
    payload.insert("spineIndex", anchor.spineIndex);
    payload.insert("charOffset", anchor.charOffset);
    payload.insert("snippet", fromUtf8(anchor.snippet));
    payload.insert("contentVersion", fromUtf8(anchor.contentVersion));
    payload.insert("fontConfigKey", m_viewport->fontConfigKey());
    if (hasBbif) {
        payload.insert("bbifGeneration", fromUtf8(bbif.generation));
        payload.insert("blockId", static_cast<qulonglong>(bbif.blockId));
        payload.insert("codepointOffset", static_cast<qulonglong>(bbif.codepointOffset));
        payload.insert("contentHash", fromUtf8(bbif.contentHash));
    }
    QMetaObject::invokeMethod(m_worker, "addBookmark", Qt::QueuedConnection,
                              Q_ARG(int, m_token), Q_ARG(QString, m_bookId),
                              Q_ARG(QVariantMap, payload));
}

void ReadingSession::onBookmarkAdded(int token, int result)
{
    if (token != m_token || !m_active) {
        return;
    }
    switch (static_cast<core::BookmarkAddResult>(result)) {
    case core::kBookmarkAdded:
        emit bookmarkAdded(true, tr("Bookmark added."));
        return;
    case core::kBookmarkDuplicate:
        emit bookmarkAdded(false, tr("This place is already bookmarked."));
        return;
    case core::kBookmarkLimit:
        emit bookmarkAdded(false, tr("This book has too many bookmarks. Remove some first."));
        return;
    case core::kBookmarkNoPosition:
        emit bookmarkAdded(false, tr("There is no reading position to bookmark yet."));
        return;
    case core::kBookmarkFailed:
        break;
    }
    emit bookmarkAdded(false, tr("The bookmark could not be saved."));
}

void ReadingSession::requestBookmarks()
{
    if (!m_active) {
        m_bookmarks.clear();
        emit bookmarksLoaded(m_bookmarks);
        return;
    }
    QMetaObject::invokeMethod(m_worker, "loadBookmarks", Qt::QueuedConnection,
                              Q_ARG(int, m_token), Q_ARG(QString, m_bookId));
}

void ReadingSession::onBookmarksLoaded(int token, const QVariantList &entries)
{
    if (token != m_token || !m_active) {
        return;
    }
    // Whole-book percent from the same core function as the footer (BookProgress); -1 when the
    // place has no code-point offset (an old bookmark of a generation that is gone) or the book
    // length is unknown.
    m_bookmarks.clear();
    for (int i = 0; i < entries.size(); ++i) {
        QVariantMap entry = entries.at(i).toMap();
        const qlonglong cp = entry.value("chapterCodepoint", -1).toLongLong();
        entry.insert("bookPermille", cp < 0 ? -1
            : m_progress.bookPermilleAt(entry.value("spineIndex").toInt(),
                                        static_cast<unsigned long>(cp)));
        m_bookmarks << entry;
    }
    emit bookmarksLoaded(m_bookmarks);
}

void ReadingSession::removeBookmark(int bookmarkId)
{
    if (!m_active) {
        return;
    }
    QMetaObject::invokeMethod(m_worker, "removeBookmark", Qt::QueuedConnection,
                              Q_ARG(int, m_token), Q_ARG(QString, m_bookId),
                              Q_ARG(int, bookmarkId));
}

void ReadingSession::goToBookmark(int bookmarkId)
{
    if (!m_active) {
        return;
    }
    // Only bookmarks this session listed can be opened: the id is looked up in that list.
    for (int i = 0; i < m_bookmarks.size(); ++i) {
        const QVariantMap entry = m_bookmarks.at(i).toMap();
        if (entry.value("id").toInt() == bookmarkId) {
            const core::Anchor target = core::makeAnchor(
                utf8(entry.value("chapterHref").toString()),
                entry.value("spineIndex").toInt(),
                entry.value("offset").toInt(),
                utf8(entry.value("snippet").toString()),
                utf8(entry.value("contentVersion").toString()));
            if (entry.value("hasBbifAnchor").toBool()) {
                const core::BbifAnchor bbifTarget = core::makeBbifAnchor(
                    utf8(entry.value("bbifGeneration").toString()),
                    target.chapterHref,
                    entry.value("chapterIndex").toInt(),
                    static_cast<unsigned long>(entry.value("blockId").toULongLong()),
                    static_cast<unsigned long>(entry.value("codepointOffset").toULongLong()),
                    target.snippet,
                    utf8(entry.value("contentHash").toString()));
                goToAnchor(target, &bbifTarget);
            } else {
                goToAnchor(target, 0);
            }
            return;
        }
    }
    qWarning() << "[bookmarks] unknown bookmark" << bookmarkId;
}

void ReadingSession::goToAnchor(const core::Anchor &target, const core::BbifAnchor *bbifTarget)
{
    if (!m_viewportObj || !m_viewport || m_hrefs.isEmpty()) {
        return;
    }
    std::vector<std::string> hrefs;
    for (int i = 0; i < m_hrefs.size(); ++i) {
        hrefs.push_back(utf8(m_hrefs.at(i)));
    }
    const int index = core::resolveChapterIndex(hrefs, target.chapterHref, target.spineIndex);
    if (index < 0) {
        return;
    }
    m_chapterIndex = index;
    emit chapterChanged();
    if (bbifTarget && fromUtf8(bbifTarget->generation) == m_generation) {
        m_viewport->goToBbifAnchor(*bbifTarget);
    } else {
        // A position stored by an older version: the viewport remaps it onto the BBIF content.
        m_viewport->goToAnchor(target);
    }
}

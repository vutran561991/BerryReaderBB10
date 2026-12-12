#include "readingsession.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>

#include "core/bbifformat.h"
#include "core/readingplan.h"
#include "ireaderviewport.h"
#include "readingworker.h"

namespace core = berryreader::core;

// Table of contents, links inside the book and chapter steps of ReadingSession. Split out of
// readingsession.cpp to keep that file under the size limit; behaviour unchanged.

void ReadingSession::requestToc()
{
    if (!m_active) {
        emit tocLoaded(QVariantList());
        return;
    }
    QMetaObject::invokeMethod(m_worker, "loadToc", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(QString, m_bookId));
}

void ReadingSession::onTocLoaded(int token, const QVariantList &entries)
{
    if (token != m_token || !m_active) {
        return;
    }
    // The whole-book percent of the start of each entry's chapter (the same BookProgress as the
    // footer); -1 when the book length is unknown.
    QVariantList shown;
    for (int i = 0; i < entries.size(); ++i) {
        QVariantMap entry = entries.at(i).toMap();
        entry.insert("bookPermille", m_progress.bookPermilleAt(entry.value("spineIndex").toInt(), 0));
        shown << entry;
    }
    emit tocLoaded(shown);
}

void ReadingSession::goToTocEntry(int spineIndex, const QString &fragment)
{
    if (!m_active || !m_viewportObj || !m_viewport ||
        spineIndex < 0 || spineIndex >= m_hrefs.size()) {
        return;
    }
    if (spineIndex == m_chapterIndex) {
        m_viewport->goToFragment(fragment);
        return;
    }
    m_chapterIndex = spineIndex;
    emit chapterChanged();
    m_viewport->goToBbifChapter(spineIndex, 0, false, fragment);
}

void ReadingSession::onLinkActivated(int chapterIndex, qulonglong blockId,
                                     qulonglong codepointOffset)
{
    if (!m_active || !m_viewportObj || !m_viewport ||
        chapterIndex < 0 || chapterIndex >= m_hrefs.size()) {
        return;
    }
    if (chapterIndex != m_chapterIndex) {
        m_chapterIndex = chapterIndex;
        emit chapterChanged();
    }
    core::BbifAnchor target;
    target.blockId = static_cast<unsigned long>(blockId);
    target.codepointOffset = static_cast<unsigned long>(codepointOffset);
    const bool hasBlock = target.blockId != core::kBbifNoBlock;
    m_viewport->goToBbifChapter(chapterIndex, hasBlock ? &target : 0, false, QString());
}

void ReadingSession::stepChapter(int direction)
{
    if (!m_active) {
        qDebug() << "[reading] chapter step ignored: no book open";
        return;
    }
    goToNeighbour(direction < 0 ? -1 : 1, false);
}

void ReadingSession::goToNeighbour(int direction, bool atEnd)
{
    const int next = core::adjacentChapter(m_chapterIndex, m_hrefs.size(), direction);
    if (next < 0 || !m_viewportObj || !m_viewport) {
        return; // first or last chapter of the book
    }
    m_chapterIndex = next;
    emit chapterChanged();
    m_viewport->goToBbifChapter(next, 0, atEnd, QString());
}

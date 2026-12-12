#include "readingsession.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QVariant>

#include <string>

#include "core/bbifanchor.h"
#include "ireaderviewport.h"
#include "readingworker.h"

namespace core = berryreader::core;

// Whole-book progress and Go to for ReadingSession: the book position the
// footer, Go to, Contents and Bookmarks share, the one-step "return to previous location" (in
// memory, cleared on close) and the jump to a BBIF place used by Go and by search results. Split
// out of readingsession.cpp to keep that file under the size limit.

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

QString ReadingSession::chapterTitleAt(int spineIndex) const
{
    return (spineIndex >= 0 && spineIndex < m_chapterTitles.size())
        ? m_chapterTitles.at(spineIndex) : QString();
}

QVariantMap ReadingSession::bookTargetPreview(int permille) const
{
    QVariantMap result;
    int spine = 0;
    unsigned long codepoint = 0;
    const bool known = m_active && m_progress.locate(permille, &spine, &codepoint);
    const int clamped = permille < 0 ? 0 : (permille > 1000 ? 1000 : permille);
    result.insert("known", known);
    // Go needs a page on screen: the move is refused before that (goToBookPermille).
    result.insert("ready", m_viewport != 0 && m_viewport->pageReady());
    result.insert("permille", known ? clamped : -1);
    result.insert("percent", known ? clamped / 10 : -1);
    result.insert("spineIndex", known ? spine : -1);
    result.insert("chapterCount", m_hrefs.size());
    result.insert("chapterTitle", known ? chapterTitleAt(spine) : QString());
    return result;
}

void ReadingSession::goToBookPermille(int permille)
{
    int spine = 0;
    unsigned long codepoint = 0;
    if (!m_active || !m_viewportObj || !m_viewport || !m_progress.locate(permille, &spine, &codepoint)) {
        return;
    }
    if (!m_viewport->pageReady()) {
        // Not dropped silently: the move would be refused, so say so.
        emit goToFailed(tr("The page is still loading. Try again in a moment."));
        return;
    }
    // The block is found on the worker (a random-access read of the content index).
    QMetaObject::invokeMethod(m_worker, "locateBookPosition", Qt::QueuedConnection,
                              Q_ARG(int, m_token), Q_ARG(QString, m_bookId),
                              Q_ARG(QString, m_generation), Q_ARG(int, spine),
                              Q_ARG(qulonglong, static_cast<qulonglong>(codepoint)));
}

void ReadingSession::onBookPositionLocated(int token, bool ok, int spineIndex, qulonglong blockId,
                                           qulonglong offsetInBlock)
{
    if (token != m_token || !m_active) {
        return;  // a closed or switched book: nothing to tell
    }
    if (!ok || !moveToBbif(spineIndex, static_cast<unsigned long>(blockId),
                           static_cast<unsigned long>(offsetInBlock), true)) {
        emit goToFailed(tr("Could not move to that place."));
    }
}

void ReadingSession::goToBbifLocation(int spineIndex, qulonglong blockId, qulonglong codepointOffset)
{
    // A refused move (page not ready, chapter out of range, anchor rejected) is said once here;
    // moveToBbif itself stays silent because onBookPositionLocated already reports for Go.
    if (!moveToBbif(spineIndex, static_cast<unsigned long>(blockId),
                    static_cast<unsigned long>(codepointOffset), true)) {
        emit goToFailed(tr("Could not move to that place."));
    }
}

bool ReadingSession::moveToBbif(int spineIndex, unsigned long blockId, unsigned long offsetInBlock,
                                bool remember)
{
    if (!m_active || !m_viewportObj || !m_viewport || !m_viewport->pageReady() ||
        spineIndex < 0 || spineIndex >= m_hrefs.size()) {
        return false;
    }
    // The place on screen is read before the move, but kept only when the move was accepted: a
    // refused jump must not offer "Return to previous location" nor change the chapter shown.
    const bool hadPlace = remember && m_viewport->hasBbifAnchor();
    const core::BbifAnchor before = hadPlace ? m_viewport->currentBbifAnchor() : core::BbifAnchor();
    const core::BbifAnchor target = core::makeBbifAnchor(
        utf8(m_generation), utf8(m_hrefs.at(spineIndex)), spineIndex, blockId, offsetInBlock,
        std::string(), std::string());
    if (!m_viewport->goToBbifAnchor(target)) {
        return false;
    }
    if (hadPlace) {
        rememberPrevious(before);
    }
    if (spineIndex != m_chapterIndex) {
        m_chapterIndex = spineIndex;
        emit chapterChanged();
    }
    return true;
}

void ReadingSession::rememberPrevious(const core::BbifAnchor &place)
{
    m_previousAnchor = place;
    if (!m_hasPrevious) {
        m_hasPrevious = true;
        emit hasPreviousChanged();
    }
}

void ReadingSession::clearPrevious()
{
    m_previousAnchor = core::BbifAnchor();
    if (m_hasPrevious) {
        m_hasPrevious = false;
        emit hasPreviousChanged();
    }
}

void ReadingSession::returnToPrevious()
{
    if (!m_hasPrevious) {
        return;
    }
    const core::BbifAnchor target = m_previousAnchor;
    if (moveToBbif(target.spineIndex, target.blockId, target.codepointOffset, false)) {
        clearPrevious();
    }
}

void ReadingSession::setBookPermille(int permille)
{
    if (permille != m_bookPermille) {
        m_bookPermille = permille;
        emit bookPermilleChanged();
    }
}

void ReadingSession::onBookMoved(int bookPermille, int spineIndex)
{
    (void)spineIndex;
    if (!m_active) {
        return;
    }
#ifdef BR_DEVTOOLS
    // Numbers only: evidence that bookMoved follows moved.
    qDebug("[progress] bookMoved permille=%d spine=%d", bookPermille, spineIndex);
#endif
    setBookPermille(bookPermille);
    emit pageCommitted();
}

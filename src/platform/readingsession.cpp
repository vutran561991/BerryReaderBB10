#include "readingsession.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <bb/cascades/Application>

#include <string>

#include "core/anchor.h"
#include "core/bbifformat.h"
#include "core/readingplan.h"
#include "bookactivity.h"
#include "ireaderviewport.h"
#ifdef BR_DEVTOOLS
#include "perfprobe.h"
#endif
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

ReadingSession::ReadingSession(const QString &storageRoot, IReaderViewport *viewport,
                               PerfProbe *perfProbe, QObject *parent)
    : QObject(parent)
    , m_worker(new ReadingWorker(storageRoot))
    , m_viewport(viewport)
    , m_viewportObj(viewport ? viewport->asQObject() : 0)
    , m_perfProbe(perfProbe)
    , m_token(0)
    , m_opening(false)
    , m_preparingShown(false)
    , m_firstFramePending(false)
    , m_active(false)
    , m_bookPermille(-1)
    , m_hasPrevious(false)
    , m_chapterIndex(-1)
    , m_dirty(false)
{
    m_worker->moveToThread(&m_thread);
    // Different thread affinity, so these connections are queued.
    connect(m_worker, SIGNAL(bookOpened(int, QVariantMap)),
            this, SLOT(onBookOpened(int, QVariantMap)));
    connect(m_worker, SIGNAL(lastBookFound(QString)), this, SIGNAL(lastBookFound(QString)));
    connect(m_worker, SIGNAL(bookPositionLocated(int, bool, int, qulonglong, qulonglong)),
            this, SLOT(onBookPositionLocated(int, bool, int, qulonglong, qulonglong)));
    connect(m_worker, SIGNAL(tocLoaded(int, QVariantList)), this, SLOT(onTocLoaded(int, QVariantList)));
    connectBookmarks();
    m_thread.start(QThread::LowPriority);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(core::kPositionSaveDelayMs);
    connect(&m_saveTimer, SIGNAL(timeout()), this, SLOT(onSaveTimer()));
    if (m_viewportObj) {
        connect(m_viewportObj.data(), SIGNAL(moved(int, int, int, bool, QString)),
                this, SLOT(onMoved(int, int, int, bool, QString)));
        // Low device memory: the process may be asked to exit or killed, so save the position now.
        connect(m_viewportObj.data(), SIGNAL(lowMemory()), this, SLOT(onLowMemory()));
        connect(m_viewportObj.data(), SIGNAL(bookMoved(int, int)),
                this, SLOT(onBookMoved(int, int)));
        // The engine could not show the book (no readable chapter, layout, damaged content).
        connect(m_viewportObj.data(), SIGNAL(nativeError(QString)),
                this, SLOT(onNativeError(QString)));
        connect(m_viewportObj.data(), SIGNAL(linkActivated(int, qulonglong, qulonglong)),
                this, SLOT(onLinkActivated(int, qulonglong, qulonglong)));
    }
    connectLifecycle();
}

ReadingSession::~ReadingSession()
{
    m_saveTimer.stop();
#ifdef BR_DEVTOOLS
    QElapsedTimer shutdownClock;
    shutdownClock.start();
#endif
    // Runs after every position save queued before it, then the thread can end.
    QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
#ifdef BR_DEVTOOLS
    qDebug("[reading] shutdown waited ms=%d", static_cast<int>(shutdownClock.elapsed()));
#endif
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
}

void ReadingSession::connectLifecycle()
{
    // The position is written when the app leaves the screen: a killed background app gets
    // no further notice. Several of these can fire for one transition; flush() only writes
    // when something changed.
    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (app) {
        connect(app, SIGNAL(thumbnail()), this, SLOT(onAppPaused()));
        connect(app, SIGNAL(invisible()), this, SLOT(onAppPaused()));
        connect(app, SIGNAL(asleep()), this, SLOT(onAppPaused()));
        connect(app, SIGNAL(manualExit()), this, SLOT(onAppPaused()));
    }
    connect(QCoreApplication::instance(), SIGNAL(aboutToQuit()), this, SLOT(onAppPaused()));
}

bool ReadingSession::active() const
{
    return m_active;
}

QString ReadingSession::title() const
{
    return m_title;
}

int ReadingSession::chapterIndex() const
{
    return m_chapterIndex;
}

int ReadingSession::chapterCount() const
{
    return m_hrefs.size();
}

void ReadingSession::openBook(const QString &bookId)
{
    close();
    m_bookId = bookId;
    // Delete, rebuild and folder removal refuse this book until the reader lets go (reset()).
    OpenBookRegistry::instance().set(bookId);
    m_opening = true;
    updatePreparing();
    m_openClock.start();
    QMetaObject::invokeMethod(m_worker, "openBook", Qt::QueuedConnection,
                              Q_ARG(int, m_token), Q_ARG(QString, bookId));
}

void ReadingSession::findLastBook()
{
    QMetaObject::invokeMethod(m_worker, "findLastBook", Qt::QueuedConnection);
}

void ReadingSession::close()
{
    flush();
    reset();
    if (m_viewportObj && m_viewport) {
        m_viewport->closeBook();
    }
}

void ReadingSession::reset()
{
    OpenBookRegistry::instance().clear();
    const bool wasActive = m_active;
    const bool hadTitle = !m_title.isEmpty();
    const bool hadChapters = !m_hrefs.isEmpty();
    ++m_token; // answers still on their way for the old book are ignored
    m_saveTimer.stop();
    m_opening = false;
    m_firstFramePending = false;
    m_active = false;
    m_dirty = false;
    m_bookId.clear();
    m_generation.clear();
    m_title.clear();
    m_hrefs.clear();
    m_chapterTitles.clear();
    m_progress = core::BookProgress();
    setBookPermille(-1);
    clearPrevious();
    m_chapterIndex = -1;
    m_bookmarks.clear();
    updatePreparing();
    if (wasActive) {
        emit activeChanged();
    }
    if (hadTitle) {
        emit titleChanged();
    }
    if (wasActive || hadChapters) {
        emit chapterChanged();
    }
}

void ReadingSession::onBookOpened(int token, const QVariantMap &info)
{
    if (token != m_token || !m_opening) {
        return;
    }
    m_opening = false;
    const int error = info.value("error").toInt();
#ifdef BR_DEVTOOLS
    if (m_perfProbe) {
        m_perfProbe->recordMs("reading.open_load", m_openClock.elapsed());
    }
#endif
    const QStringList hrefs = info.value("hrefs").toStringList();
    const int start = info.value("startIndex").toInt();
    if (error != core::kReadingOk || !m_viewportObj || !m_viewport ||
        start < 0 || start >= hrefs.size()) {
        const QString reason = errorText(error);
        const bool canRebuild =
            core::readingErrorOffersRebuild(static_cast<core::ReadingError>(error));
        reset();
        if (m_viewportObj) {
            emit failed(reason, canRebuild,
                        error == core::kReadingFilesMissing || error == core::kReadingUnavailable);
        }
        return;
    }

    m_title = info.value("title").toString();
    m_hrefs = hrefs;
    m_chapterIndex = start;
    m_active = true;
    m_generation = info.value("generation").toString();
    emit activeChanged();
    emit titleChanged();
    emit chapterChanged();

    core::BbifAnchor bbifRestore;
    const bool hasBbif = info.value("hasBbifPosition").toBool();
    if (hasBbif) {
        bbifRestore = core::makeBbifAnchor(
            utf8(m_generation), utf8(info.value("bbifHref").toString()),
            info.value("bbifSpine").toInt(),
            static_cast<unsigned long>(info.value("bbifBlockId").toULongLong()),
            static_cast<unsigned long>(info.value("bbifCpOffset").toULongLong()),
            utf8(info.value("bbifSnippet").toString()),
            utf8(info.value("bbifHash").toString()));
    }
    m_chapterTitles = info.value("chapterTitles").toStringList();
    std::vector<unsigned long> codepoints;
    const QVariantList counts = info.value("chapterCodepoints").toList();
    for (int i = 0; i < counts.size(); ++i) {
        codepoints.push_back(static_cast<unsigned long>(counts.at(i).toULongLong()));
    }
    m_progress = core::BookProgress(codepoints);
    // Before openBbifBook, so the first frame already carries the whole-book position.
    m_viewport->setBookProgress(codepoints);
    m_firstFramePending = true;
    m_viewport->openBbifBook(m_bookId, m_generation, m_hrefs, start,
                             hasBbif ? &bbifRestore : 0, false, QString());
}

void ReadingSession::onMoved(int, int, int, bool, const QString &edge)
{
    if (!m_active) {
        return;
    }
    if (m_firstFramePending) {
        m_firstFramePending = false;
        updatePreparing();
        if (syncChapterFromViewport()) {
            // The engine opened another chapter than the stored one (the stored chapter has no
            // content). The stored position stays as it is until the user moves.
            return;
        }
    }
    markDirty();
    // A page turn that cannot progress is a turn past the edge of the chapter.
    if (edge == QLatin1String("end")) {
        // The neighbour is the one of the chapter on screen, which an earlier skip of an empty
        // chapter may have moved away from m_chapterIndex (else the turn would reopen it).
        syncChapterFromViewport();
        goToNeighbour(1, false);
    } else if (edge == QLatin1String("start")) {
        syncChapterFromViewport();
        // Backwards past the top: the previous chapter opens on its last page.
        goToNeighbour(-1, true);
    }
}

bool ReadingSession::syncChapterFromViewport()
{
    core::Anchor shown;
    if (!currentBookAnchor(&shown) || shown.spineIndex == m_chapterIndex) {
        return false;
    }
    m_chapterIndex = shown.spineIndex;
    emit chapterChanged();
    return true;
}

void ReadingSession::markDirty()
{
    m_dirty = true;
    // Not restarted by every move: during continuous reading a restart would postpone the
    // save for ever. The save fires kPositionSaveDelayMs after the first unsaved change and
    // writes the latest position.
    if (!m_saveTimer.isActive()) {
        m_saveTimer.start();
    }
}

void ReadingSession::onSaveTimer()
{
    flush();
}

void ReadingSession::onAppPaused()
{
    flush();
}

void ReadingSession::onLowMemory()
{
    flush();
}

void ReadingSession::flush()
{
    m_saveTimer.stop();
    core::Anchor anchor;
    if (!m_dirty || !currentBookAnchor(&anchor)) {
        return;
    }
    m_dirty = false;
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
        // The whole-book percent from the same counts as the footer (BookProgress), for the
        // library list; -1 when the book length is not known.
        const int permille = m_progress.bookPermilleAt(
            anchor.spineIndex, static_cast<unsigned long>(anchor.charOffset < 0 ? 0 : anchor.charOffset));
        payload.insert("bookPercent", permille < 0 ? -1 : permille / 10);
    }
    QMetaObject::invokeMethod(m_worker, "saveAnchor", Qt::QueuedConnection,
                              Q_ARG(QString, m_bookId), Q_ARG(QVariantMap, payload));
}

bool ReadingSession::currentBookAnchor(core::Anchor *anchor) const
{
    if (!m_active || !m_viewportObj || !m_viewport) {
        return false;
    }
    const core::Anchor &current = m_viewport->currentAnchor();
    // The bridge's anchor belongs to this book only once its chapter has been prepared: until
    // then it can still be the one of the sample or of the previous chapter's book.
    const int index = current.spineIndex;
    if (index < 0 || index >= m_hrefs.size() ||
        core::makeAnchor(utf8(m_hrefs.at(index)), 0, 0, std::string(), std::string()).chapterHref
            != current.chapterHref) {
        return false;
    }
    *anchor = current;
    return true;
}

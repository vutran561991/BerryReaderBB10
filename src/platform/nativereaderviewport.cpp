#include "nativereaderviewport.h"

#include <bb/MemoryInfo>
#include <bb/cascades/Application>
#include <bb/cascades/Control>
#include <QtCore/QDebug>

#include <cstring>

#include "core/pixelcanvas.h"
#include "fontworker.h"
#include "nativereaderengine.h"
#ifdef BR_DEVTOOLS
#include "perfprobe.h"
#endif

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

NativeReaderViewport::NativeReaderViewport(const QString &storageRoot, PerfProbe *perfProbe,
                                           QObject *parent)
    : QObject(parent)
    , m_perfProbe(perfProbe)
    , m_session(1)
    , m_pool(&m_session)
    , m_engine(new NativeReaderEngine(storageRoot, FontWorker::bundledFontsDirectory(), &m_session))
    , m_surfaceBackend(QString::fromLatin1("cpu"))
    , m_appPaused(false)
    , m_pageReady(false)
    , m_token(1)
    , m_previewSerial(0)
    , m_previewRetries(0)
    , m_memoryInfo(0)
    , m_hasBbifAnchor(false)
    , m_lastWidth(0)
    , m_lastHeight(0)
    , m_profile(core::kProfileBalanced)
    , m_smoothPageStep(false)
    , m_inputInFlight(false)
    , m_inFlightTag(0)
    , m_nextInputTag(0)
    , m_viewHeight(800)
    , m_framesPresented(0)
    , m_framesUnchanged(0)
    , m_repaintRequested(false)
#ifdef BR_DEVTOOLS
    , m_presentMs(-1)
#endif
    , m_slideInputMs(-1)
    , m_slideFirstTick(false)
{
    m_clock.start();
    m_cpuSurface.setListener(this);
    m_gpuSurface.setListener(this);
    m_animTimer.setInterval(16);
    m_animTimer.setSingleShot(false);
    connect(&m_animTimer, SIGNAL(timeout()), this, SLOT(onAnimationTick()));
    connect(&m_pool, SIGNAL(jobFinished(int)), this, SLOT(onJobFinished(int)), Qt::QueuedConnection);
    m_engine->setWorkerPool(&m_pool);
    m_engine->moveToThread(&m_pool);
    connect(m_engine, SIGNAL(frameRendered(int, QByteArray, QVariantMap)),
            this, SLOT(onFrameRendered(int, QByteArray, QVariantMap)));
    connect(m_engine, SIGNAL(openFailed(int, QString)),
            this, SLOT(onOpenFailed(int, QString)));
    connect(m_engine, SIGNAL(memoryTrimmed(int, qulonglong)),
            this, SLOT(onMemoryTrimmed(int, qulonglong)));
    connect(m_engine, SIGNAL(layoutCacheCleared(bool, int)),
            this, SLOT(onLayoutCacheCleared(bool, int)));
    connect(m_engine, SIGNAL(stylePreviewRendered(int, QByteArray, int, int)),
            this, SLOT(onStylePreviewRendered(int, QByteArray, int, int)));
    connect(m_engine, SIGNAL(stylePreviewSkipped(int)),
            this, SLOT(onStylePreviewSkipped(int)));
    m_pool.start(QThread::NormalPriority);

    // The low-memory notification of the 10.3.1 SDK is bb::MemoryInfo::lowMemory (the Application
    // class has no such signal). The caches are bounded by CacheBudget anyway, so a device that
    // never sends it only loses the early give-back, not the bounds.
    m_memoryInfo = new bb::MemoryInfo(this);
    connect(m_memoryInfo, SIGNAL(lowMemory(bb::LowMemoryWarningLevel::Type)),
            this, SLOT(onLowMemory(bb::LowMemoryWarningLevel::Type)));

    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (app) {
        connect(app, SIGNAL(thumbnail()), this, SLOT(onAppBackgrounded()));
        connect(app, SIGNAL(invisible()), this, SLOT(onAppBackgrounded()));
        connect(app, SIGNAL(asleep()), this, SLOT(onAppBackgrounded()));
        connect(app, SIGNAL(fullscreen()), this, SLOT(onAppForegrounded()));
        connect(app, SIGNAL(awake()), this, SLOT(onAppForegrounded()));
    }
}

NativeReaderViewport::~NativeReaderViewport()
{
    detach();
    m_animTimer.stop();
    // Joins the worker first: shutdown() then runs here, with nothing else touching the engine.
    m_pool.stopAndWait();
    m_engine->shutdown();
    delete m_engine;
}

IRenderSurface *NativeReaderViewport::activeSurface()
{
    return m_surfaceBackend == QLatin1String("gpu")
        ? static_cast<IRenderSurface *>(&m_gpuSurface)
        : static_cast<IRenderSurface *>(&m_cpuSurface);
}

void NativeReaderViewport::reattachActiveSurface()
{
    m_cpuSurface.detachControl();
    m_gpuSurface.detachControl();
    // A detached display shows nothing: the held page has to be shown again after the attach.
    m_visibility.displayLost();
    IRenderSurface *surface = activeSurface();
    QObject *ctrlObj = (m_surfaceBackend == QLatin1String("gpu")) ? m_gpuView.data() : m_cpuView.data();
    bb::cascades::Control *ctrl = qobject_cast<bb::cascades::Control *>(ctrlObj);
    if (ctrl && !surface->attachControl(ctrl)) {
        qWarning() << "[native] surface attach failed:" << surface->lastError();
    }
    surface->setPaused(m_appPaused);
    if (surface != &m_cpuSurface) {
        m_cpuSurface.releaseBuffers();  // the backend not in use keeps no frame
        m_frameHolder.released(&m_cpuSurface);
    }
    tryPresent();
    commitIfDue();
}

void NativeReaderViewport::attachControls(QObject *cpuImageView, QObject *gpuForeignWindow)
{
    m_cpuView = cpuImageView;
    m_gpuView = gpuForeignWindow;
    reattachActiveSurface();
}

void NativeReaderViewport::detach()
{
    m_cpuSurface.detachControl();
    m_gpuSurface.detachControl();
    m_cpuView = 0;
    m_gpuView = 0;
    resetInput();
    m_pageReady = false;
    m_lastPixels.clear();
    m_frameHolder.clear();
    m_lastWidth = 0;
    m_lastHeight = 0;
    m_visibility.reset();
    m_pendingMeta.clear();
    m_linkBoxes.clear();
    m_cpuSurface.releaseBuffers();
}

void NativeReaderViewport::setSurfaceBackend(const QString &backend)
{
    const QString norm = (backend == QLatin1String("gpu")) ? "gpu" : "cpu";
    if (norm == m_surfaceBackend) {
        return;
    }
    m_surfaceBackend = norm;
    reattachActiveSurface();
}

QString NativeReaderViewport::surfaceBackend() const
{
    return m_surfaceBackend;
}

void NativeReaderViewport::onAppBackgrounded()
{
    m_appPaused = true;
    activeSurface()->setPaused(true);
    releaseShownFrame();
}

void NativeReaderViewport::onAppForegrounded()
{
    m_appPaused = false;
    // The surface shows a frame it was holding and tells onWaitingFrameShown(); a frame whose
    // present had failed is handed over again here.
    activeSurface()->setPaused(false);
    tryPresent();
    commitIfDue();
}

void NativeReaderViewport::loadSample()
{
    m_token = m_session.advance();
    resetInput();
    resetFrameState();
    m_expectedGeneration.clear();
    m_pageReady = false;
    m_hasBbifAnchor = false;
    // A barrier: nothing queued later may run before the page it is meant for exists.
    submitCommand("openSample", core::kPrioLayoutVisible, m_token, QVariant(), QVariant(), 0,
                  core::kTaskBarrier);
}

bool NativeReaderViewport::openBbifBook(const QString &bookId, const QString &generation,
                                        const QStringList &chapterHrefs, int spineIndex,
                                        const core::BbifAnchor *restore, bool atEnd,
                                        const QString &fragment)
{
    m_token = m_session.advance();
    resetInput();
    resetFrameState();
    m_expectedGeneration = generation;
    m_pageReady = false;
    m_hasBbifAnchor = false;
    QVariantMap params;
    params.insert("bookId", bookId);
    params.insert("generation", generation);
    params.insert("chapterHrefs", chapterHrefs);
    params.insert("spineIndex", spineIndex);
    params.insert("hasRestore", restore != 0);
    if (restore != 0) {
        params.insert("restoreBlockId", static_cast<qulonglong>(restore->blockId));
        params.insert("restoreCpOffset", static_cast<qulonglong>(restore->codepointOffset));
    }
    params.insert("atEnd", atEnd);
    params.insert("fragment", fragment);
    submitCommand("openBook", core::kPrioLayoutVisible, m_token, params, QVariant(), 0,
                  core::kTaskBarrier);
    return true;
}

void NativeReaderViewport::setBookProgress(const std::vector<unsigned long> &chapterCodepoints)
{
    m_progress = core::BookProgress(chapterCodepoints);
}

bool NativeReaderViewport::goToBbifChapter(int spineIndex, const core::BbifAnchor *restore,
                                           bool atEnd, const QString &fragment)
{
    m_token = m_session.advance();
    resetInput();
    resetFrameState();
    m_pageReady = false;
    QVariantMap params;
    params.insert("spineIndex", spineIndex);
    params.insert("hasRestore", restore != 0);
    if (restore != 0) {
        params.insert("restoreBlockId", static_cast<qulonglong>(restore->blockId));
        params.insert("restoreCpOffset", static_cast<qulonglong>(restore->codepointOffset));
    }
    params.insert("atEnd", atEnd);
    params.insert("fragment", fragment);
    submitCommand("goToChapter", core::kPrioLayoutVisible, m_token, params, QVariant(), 0,
                  core::kTaskBarrier);
    return true;
}

void NativeReaderViewport::closeBook()
{
    // Advancing the session makes every queued or running command of the old book stale, so
    // it stops at its next checkpoint; the queued closeBook then releases the engine state.
    m_token = m_session.advance();
    resetInput();
    resetFrameState();
    m_expectedGeneration.clear();
    m_pageReady = false;
    m_hasBbifAnchor = false;
    m_progress = core::BookProgress();
    m_anchor = core::Anchor();
    m_bbifAnchor = core::BbifAnchor();
    m_lastPixels = QByteArray();
    m_cpuSurface.releaseBuffers();
    m_frameHolder.clear();
    // Always runs, even though the session advanced past it: it only releases state.
    submitCommand("closeBook", core::kPrioLayoutVisible, m_token, QVariant(), QVariant(), 0,
                  core::kTaskBarrier | core::kTaskKeepWhenStale);
#ifdef BR_DEVTOOLS
    if (m_perfProbe) {
        m_perfProbe->recordMemory("native.book.close");
    }
#endif
}

void NativeReaderViewport::goToFragment(const QString &fragment)
{
    submitCommand("goToFragment", core::kPrioLayoutVisible, m_token, fragment);
}

bool NativeReaderViewport::goToAnchor(const core::Anchor &target)
{
    if (!m_pageReady) {
        return false;
    }
    QVariantMap params;
    params.insert("chapterHref", fromUtf8(target.chapterHref));
    params.insert("spineIndex", target.spineIndex);
    params.insert("charOffset", target.charOffset);
    params.insert("snippet", fromUtf8(target.snippet));
    params.insert("contentVersion", fromUtf8(target.contentVersion));
    submitCommand("goToLegacyAnchor", core::kPrioLayoutVisible, m_token, params);
    return true;
}

bool NativeReaderViewport::goToBbifAnchor(const core::BbifAnchor &target)
{
    if (!m_pageReady) {
        return false;
    }
    QVariantMap params;
    params.insert("generation", fromUtf8(target.generation));
    params.insert("spineIndex", target.spineIndex);
    params.insert("blockId", static_cast<qulonglong>(target.blockId));
    params.insert("codepointOffset", static_cast<qulonglong>(target.codepointOffset));
    submitCommand("goToBbifAnchor", core::kPrioLayoutVisible, m_token, params);
    return true;
}

void NativeReaderViewport::goTo(int offset)
{
    submitCommand("goToOffset", core::kPrioLayoutVisible, m_token, offset);
}

void NativeReaderViewport::requestAnchor()
{
    emit anchorReported(m_anchor.charOffset, fromUtf8(m_anchor.snippet));
}

void NativeReaderViewport::pushStyleToEngine()
{
    QVariantMap params;
    params.insert("fontSize", m_style.fontSize);
    params.insert("lineHeightPct", m_style.lineHeightPct);
    params.insert("marginPx", m_style.marginPx);
    params.insert("align", fromUtf8(m_style.align));
    params.insert("paper", fromUtf8(m_style.paper));
    params.insert("paperCustom", fromUtf8(m_style.paperCustom));
    params.insert("paragraphSpacing", fromUtf8(m_style.paragraphSpacing));
    params.insert("firstLineIndent", fromUtf8(m_style.firstLineIndent));
    params.insert("paged", m_style.paged);
    // The newest style is all that matters, and it must survive a book switch (the next book
    // is shown with it).
    submitCommand("setStyle", core::kPrioLayoutVisible, m_token, params, QVariant(),
                  kGroupStyle, core::kTaskKeepWhenStale);
}

void NativeReaderViewport::applyStyle(const core::ReaderStyle &style)
{
    const bool paged = m_style.paged;
    m_style = core::clampReaderStyle(style);
    m_style.paged = paged;
    pushStyleToEngine();
}

void NativeReaderViewport::setFont(const core::FontSelection &font)
{
    m_font = core::safeFontSelection(font);
    QString customUrl;
    if (core::isCustomFontId(m_font.fontId) && !m_font.faces.empty()) {
        customUrl = fromUtf8(m_font.faces[0].url);
    }
    submitCommand("setFont", core::kPrioLayoutVisible, m_token, fromUtf8(m_font.fontId), customUrl,
                  kGroupFont, core::kTaskKeepWhenStale);
}

QString NativeReaderViewport::fontConfigKey() const
{
    return fromUtf8(core::fontConfigKey(m_font.fontId, m_style));
}

void NativeReaderViewport::setMode(bool paged)
{
    m_style.paged = paged;
    pushStyleToEngine();
}

void NativeReaderViewport::relayout()
{
    submitCommand("relayout", core::kPrioLayoutVisible, m_token, QVariant(), QVariant(),
                  kGroupRelayout);
}

void NativeReaderViewport::setViewportSize(int width, int height)
{
    if (width <= 0 || height <= 0) return;
    m_viewHeight = height;
    submitCommand("setViewportSize", core::kPrioLayoutVisible, m_token, width, height,
                  kGroupViewport, core::kTaskKeepWhenStale);
}

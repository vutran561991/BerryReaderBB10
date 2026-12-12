#ifndef BERRYREADER_PLATFORM_NATIVEREADERVIEWPORT_H
#define BERRYREADER_PLATFORM_NATIVEREADERVIEWPORT_H

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtCore/QVariantMap>
#include <bb/LowMemoryWarningLevel>

#include <vector>

#include "core/bookprogress.h"
#include "core/framestate.h"
#include "core/inputcoalescer.h"
#include "core/linkhit.h"
#include "core/renderscheduler.h"
#include "cpurendersurface.h"
#include "gpurendersurface.h"
#include "ireaderviewport.h"
#include "nativeworkerpool.h"
#include "sessiontoken.h"

namespace bb {
class MemoryInfo;
}

class NativeReaderEngine;
class PerfProbe;

/**
 * UI-thread native reader viewport implementing IReaderViewport.
 * Owns CpuRenderSurface ("cpu", default), GpuRenderSurface ("gpu"), and the NativeWorkerPool
 * (one worker thread) hosting NativeReaderEngine. All shaping, BBIF I/O, layout, and
 * rasterization run on the worker thread; Cascades ImageView / ForeignWindowControl and EGL
 * context stay strictly on the UI thread.
 *
 * Every command to the engine is a job with a priority (core::RenderScheduler): page steps and
 * scrolls first, layout and style next, speculative preloads last. Page steps and scroll deltas
 * pass through core::InputCoalescer: one input job is in flight at a time, so a burst of touch
 * moves is merged into few scrolls while every page step is still delivered once, in order.
 * In scroll mode a page step is animated (core::ScrollAnimation, a timer that exists only while
 * an animation runs) when the "animated page step" toggle is on and the profile is not Eco. A static page
 * runs no timer, no job and no frame loop.
 */
class NativeReaderViewport : public QObject, public IReaderViewport, public IRenderSurfaceListener
{
    Q_OBJECT

public:
    NativeReaderViewport(const QString &storageRoot, PerfProbe *perfProbe, QObject *parent = 0);
    ~NativeReaderViewport();

    /** Binds the Cascades ImageView (cpu) and ForeignWindowControl (gpu) from ReaderPage.qml. */
    void attachControls(QObject *cpuImageView, QObject *gpuForeignWindow);
    /** Detaches both surface controls safely. */
    void detach();
    /** Selects "cpu" (default) or "gpu" surface backend. */
    void setSurfaceBackend(const QString &backend);
    QString surfaceBackend() const;
    /** "balanced" (default) or "eco": preload window, queue caps and slide animation. */
    void setPerformanceProfile(const QString &profile);
    QString performanceProfile() const;
    /** Animated page step in scroll mode (default off; Eco ignores it). */
    void setSmoothPageStep(bool on);

    /** The worker pool (diagnostics and self-tests; its queue is fed only by this viewport). */
    NativeWorkerPool *workerPool() { return &m_pool; }
    /** Frames shown, and frames the engine reported as unchanged (nothing drawn). */
    unsigned long framesPresented() const { return m_framesPresented; }
    unsigned long framesUnchanged() const { return m_framesUnchanged; }
    /** Input commands merged or refused by the coalescer, and animations superseded. */
    const berryreader::core::InputCoalescer &inputCoalescer() const { return m_input; }
    unsigned long animationsSuperseded() const { return m_anim.supersededCount(); }
    bool animationRunning() const { return m_anim.active(); }

    /**
     * Asks the worker to delete every book's layout cache (L3); answered by layoutCacheCleared().
     * Bookmarks, positions, `original/`, fonts and covers are never touched.
     */
    void clearLayoutCache();

    /** A frame the surface had accepted while paused or unattached is on the display now. */
    void onWaitingFrameShown();

    // IReaderViewport
    QObject *asQObject() { return this; }
    void loadSample();
    bool openBbifBook(const QString &bookId, const QString &generation,
                      const QStringList &chapterHrefs, int spineIndex,
                      const berryreader::core::BbifAnchor *restore, bool atEnd,
                      const QString &fragment = QString());
    bool goToBbifChapter(int spineIndex, const berryreader::core::BbifAnchor *restore,
                         bool atEnd, const QString &fragment = QString());
    void setBookProgress(const std::vector<unsigned long> &chapterCodepoints);
    void closeBook();
    void goToFragment(const QString &fragment);
    bool goToAnchor(const berryreader::core::Anchor &target);
    bool goToBbifAnchor(const berryreader::core::BbifAnchor &target);
    void move(int dir);
    void scrollBy(int deltaY);
    void goTo(int offset);
    void requestAnchor();
    bool hasLinkAt(int x, int y) const;
    bool followLinkAt(int x, int y);
    void applyStyle(const berryreader::core::ReaderStyle &style);
    void setFont(const berryreader::core::FontSelection &font);
    QString fontConfigKey() const;
    void setMode(bool paged);
    bool pageReady() const { return m_pageReady; }
    void relayout();
    void setViewportSize(int width, int height);
    void renderStylePreview(const berryreader::core::ReaderStyle &style,
                            const berryreader::core::FontSelection &font, int width, int height);
    void cancelStylePreview();
    const berryreader::core::Anchor &currentAnchor() const { return m_anchor; }
    berryreader::core::BbifAnchor currentBbifAnchor() const { return m_bbifAnchor; }
    bool hasBbifAnchor() const { return m_hasBbifAnchor; }

Q_SIGNALS:
    void ready(int pages);
    void moved(int page, int pages, int permille, bool paged, const QString &edge);
    /** Whole-book position (-1: unknown) and chapter on screen, emitted right after moved(). */
    void bookMoved(int bookPermille, int spineIndex);
    void progressChanged(int percent);
    void anchorReported(int offset, const QString &snippet);
    void linkActivated(int chapterIndex, qulonglong blockId, qulonglong codepointOffset);
    void openFailed(const QString &reason);
    /**
     * Emitted first on a device low-memory warning (before caches shrink) so ReadingSession can
     * write the reading position at once: a process that is killed gets no further notice.
     */
    void lowMemory();
    /** Answer to clearLayoutCache(). */
    void layoutCacheCleared(bool ok, int books);
    /** A style preview frame, only for the newest request (see IReaderViewport). */
    void stylePreviewRendered(int serial, const QByteArray &rgbaPixels, int width, int height);

private Q_SLOTS:
    void onStylePreviewSkipped(int serial);
    void onLowMemory(bb::LowMemoryWarningLevel::Type level);
    void onMemoryTrimmed(int pressure, qulonglong freedBytes);
    void onLayoutCacheCleared(bool ok, int books);
    void onStylePreviewRendered(int serial, const QByteArray &rgbaPixels, int width, int height);
    void onFrameRendered(int token, const QByteArray &rgbaPixels, const QVariantMap &meta);
    void onJobFinished(int tag);
    void onAnimationTick();
    void onOpenFailed(int token, const QString &reason);
    void onAppBackgrounded();
    void onAppForegrounded();

private:
    Q_DISABLE_COPY(NativeReaderViewport)

    /** Queues one engine slot as a job of the current session (nativeviewportinput.cpp). */
    unsigned long submitCommand(const char *slot, int priority, const QVariant &a0 = QVariant(),
                                const QVariant &a1 = QVariant(), const QVariant &a2 = QVariant(),
                                unsigned long group = 0, unsigned flags = 0, int tag = 0);
    void pumpInput();
    /** Queues the kept style-preview request as the idle-priority job (nativeviewportpreview.cpp). */
    void submitPreview();
#ifdef BR_DEVTOOLS
    /** Hands the diagnostic figures of one shown frame to PerfProbe (nativeviewportdiag.cpp). */
    void recordFrameDiagnostics(const QVariantMap &meta, bool presented, qint64 presentMs,
                                qint64 inputToVisibleMs);
#endif
    void resetInput();
    void startSlide(int dir);

    IRenderSurface *activeSurface();
    void reattachActiveSurface();
    berryreader::core::PresentOutcome presentPixels(const QByteArray &rgbaPixels, int width,
                                                    int height);
    /**
     * Presents the held page when it is neither shown nor waiting: from the engine's pixels, or
     * from the surface that already holds them; asks the engine for the page when neither has it.
     */
    void tryPresent();
    /** Reports the frame (anchor, ready, moved, latency) once its page is really visible. */
    void commitIfDue();
    void commitFrame(const QVariantMap &meta);
    /** Asks the engine to send the page again with pixels (nothing held to show). */
    void requestRepaint();
    void resetFrameState();
    /** Frees the frame buffers of a page the display already shows (background, low memory). */
    void releaseShownFrame();
    void pushStyleToEngine();

    PerfProbe *m_perfProbe;
    SessionToken m_session;   ///< Declared before m_pool and m_engine: both keep a pointer to it.
    NativeWorkerPool m_pool;  ///< Declared before m_engine: the engine keeps a pointer to it.
    NativeReaderEngine *m_engine;
    CpuRenderSurface m_cpuSurface;
    GpuRenderSurface m_gpuSurface;
    QPointer<QObject> m_cpuView;
    QPointer<QObject> m_gpuView;

    QString m_surfaceBackend;
    bool m_appPaused;
    bool m_pageReady;
    int m_token;
    int m_previewSerial;  ///< Newest style-preview request; an older answer is dropped (UI thread).
    QVariantMap m_previewParams;  ///< Parameters of that request, kept for one bounded resubmit.
    int m_previewRetries;         ///< Resubmits of that request (at most kMaxPreviewRetries).
    QString m_expectedGeneration;  ///< Generation of the open book; frames of another one are dropped.
    bb::MemoryInfo *m_memoryInfo;

    berryreader::core::ReaderStyle m_style;
    berryreader::core::FontSelection m_font;
    berryreader::core::Anchor m_anchor;
    berryreader::core::BbifAnchor m_bbifAnchor;
    bool m_hasBbifAnchor;
    berryreader::core::BookProgress m_progress;  ///< Chapter code points of the open book (UI thread only).

    QByteArray m_lastPixels;  ///< Pixels from the engine until a surface has accepted them.
    berryreader::core::FrameHolder m_frameHolder;
    int m_lastWidth;
    int m_lastHeight;

    // Input coalescing, scroll animation and the profile.
    berryreader::core::InputCoalescer m_input;
    berryreader::core::ScrollAnimation m_anim;
    QTimer m_animTimer;        ///< Runs only while m_anim is active.
    QElapsedTimer m_clock;
    berryreader::core::PerformanceProfile m_profile;
    bool m_smoothPageStep;     ///< User toggle reader.smoothPageStep (default off).
    bool m_inputInFlight;      ///< An input job was sent and has not finished yet.
    int m_inFlightTag;
    int m_nextInputTag;
    int m_viewHeight;          ///< Last viewport height, for the size of an animated step.
    unsigned long m_framesPresented;
    unsigned long m_framesUnchanged;
    // Visibility of the held page and the input latency samples.
    berryreader::core::FrameVisibility m_visibility;
    berryreader::core::InputLatencyTracker m_latency;
    QVariantMap m_pendingMeta;  ///< Meta of the newest frame whose commit is still due.
    std::vector<berryreader::core::LinkBox> m_linkBoxes;  ///< Links of the page on screen.
    bool m_repaintRequested;    ///< A repaint was asked and no pixels came yet.
#ifdef BR_DEVTOOLS
    qint64 m_presentMs;         ///< Time the synchronous present of the held frame took, -1 for none.
#endif
    qint64 m_slideInputMs;      ///< m_clock time of the input that started the running slide.
    bool m_slideFirstTick;      ///< The next tick of the slide is the one the sample is taken from.
};

#endif

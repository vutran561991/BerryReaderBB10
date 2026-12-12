// Frame presentation of NativeReaderViewport (UI thread): shows a frame the engine rendered on
// the worker and, only once the page is really on the display, updates the anchors and emits the
// reader signals (split from nativereaderviewport.cpp to keep each translation unit small).
//
// Three things are kept apart (review of b95c352, item 3):
//  - the engine PAINTED the frame (it believes the page is shown and later sends "unchanged");
//  - the surface ACCEPTED it (a paused surface says yes and shows it on resume);
//  - the display SHOWS it (core::FrameVisibility).
// ready/moved, the saved reading position and the input latency sample belong to the third.
#include "nativereaderviewport.h"

#include "core/pixelcanvas.h"
#include "linkmeta.h"
#ifdef BR_DEVTOOLS
#include "perfprobe.h"
#endif
#include "core/readercommand.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

core::PresentOutcome NativeReaderViewport::presentPixels(const QByteArray &rgbaPixels, int width,
                                                         int height)
{
    IRenderSurface *surface = activeSurface();
    if (!surface->resize(width, height)) {
        return core::kPresentFailed;
    }
    core::PixelCanvas *canvas = surface->beginFrame();
    if (!canvas || !canvas->isValid()) {
        return core::kPresentFailed;
    }
    const int srcStride = width * 4;
    if (rgbaPixels.size() < srcStride * height) {
        return core::kPresentFailed;
    }
    const unsigned char *src = reinterpret_cast<const unsigned char *>(rgbaPixels.constData());
    canvas->copyPremultipliedRgba(src, width, height, srcStride);
    return surface->presentFrame();
}

void NativeReaderViewport::resetFrameState()
{
    // A new session: the page held for the old book says nothing about the new one.
    m_visibility.reset();
    m_pendingMeta.clear();
    m_linkBoxes.clear();
    m_frameHolder.clear();
    m_repaintRequested = false;
#ifdef BR_DEVTOOLS
    m_presentMs = -1;
#endif
}

void NativeReaderViewport::tryPresent()
{
    // A page that is shown, or waits inside a paused surface, needs nothing more.
    if (m_visibility.shown() || m_visibility.waiting()) {
        return;
    }
    IRenderSurface *surface = activeSurface();
    const bool fromPixels = !m_lastPixels.isEmpty() && m_lastWidth > 0 && m_lastHeight > 0;
    if (fromPixels || m_frameHolder.heldBy(surface)) {
#ifdef BR_DEVTOOLS
        const qint64 presentStart = m_clock.elapsed();
#endif
        const core::PresentOutcome outcome =
            fromPixels ? presentPixels(m_lastPixels, m_lastWidth, m_lastHeight)
                       : surface->presentFrame();
        m_visibility.presented(outcome);
        // The surface has the frame now: a second full copy of it is not kept.
        if (m_frameHolder.presented(surface, outcome)) {
            m_lastPixels = QByteArray();
        }
        if (outcome == core::kPresentShown) {
            ++m_framesPresented;
#ifdef BR_DEVTOOLS
            m_presentMs = m_clock.elapsed() - presentStart;
#endif
        }
    }
    // Nothing holds the page any more: the engine sends it again.
    if (m_pageReady && m_visibility.needsPresent() && m_lastPixels.isEmpty()) {
        requestRepaint();
    }
}

void NativeReaderViewport::requestRepaint()
{
    if (m_repaintRequested) {
        return;
    }
    m_repaintRequested = true;
    submitCommand("repaint", core::kPrioLayoutVisible, m_token, QVariant(), QVariant(),
                  kGroupRepaint);
}

void NativeReaderViewport::onWaitingFrameShown()
{
    m_visibility.shownLater();
    if (m_visibility.shown()) {
        ++m_framesPresented;
    }
    commitIfDue();
}

void NativeReaderViewport::onFrameRendered(int token, const QByteArray &rgbaPixels,
                                           const QVariantMap &meta)
{
    if (token != m_token) {
        return;
    }
    const QString generation = meta.value("generation").toString();
    const bool isBook = meta.value("isBook").toBool();
    // A frame of another generation than the one opened can only be a stale leftover.
    if (isBook && !m_expectedGeneration.isEmpty() && generation != m_expectedGeneration) {
        return;
    }
    const bool damaged = meta.value("damaged", true).toBool();

    // A frame that was still waiting to become visible is replaced: it is never reported as
    // seen, and the input that asked for it gets no latency sample.
#ifdef BR_DEVTOOLS
    if (m_visibility.commitPending()) {
        m_latency.abandon(m_pendingMeta.value("inputTag").toInt());
    }
#endif
    m_visibility.frameArrived(damaged);
    m_pendingMeta = meta;
    m_pageReady = true;
#ifdef BR_DEVTOOLS
    m_presentMs = -1;
#endif
    if (damaged) {
        m_lastPixels = rgbaPixels;
        m_frameHolder.clear();  // every surface buffer holds an older page
        m_lastWidth = meta.value("width").toInt();
        m_lastHeight = meta.value("height").toInt();
        m_repaintRequested = false;
    } else {
        // Render on demand: the engine found the page unchanged and sent no pixels. Whether the
        // page is on the display, or has to be presented again, is the visibility state's call.
        ++m_framesUnchanged;
    }
    tryPresent();
    commitIfDue();
}

void NativeReaderViewport::commitIfDue()
{
    if (!m_visibility.commitDue()) {
        return;
    }
    const QVariantMap meta = m_pendingMeta;
    m_visibility.committed();
    commitFrame(meta);
}

void NativeReaderViewport::commitFrame(const QVariantMap &meta)
{
    const QString chapterHref = meta.value("chapterHref").toString();
    const int spineIndex = meta.value("spineIndex").toInt();
    const unsigned long blockId = static_cast<unsigned long>(meta.value("blockId").toULongLong());
    const unsigned long codepointOffset =
        static_cast<unsigned long>(meta.value("codepointOffset").toULongLong());
    const int legacyOffset = meta.value("legacyOffset").toInt();
    const QString snippet = meta.value("snippet").toString();
    const QString contentHash = meta.value("contentHash").toString();
    const QString generation = meta.value("generation").toString();
    const bool isBook = meta.value("isBook").toBool();
    const int page = meta.value("page").toInt();
    const int pages = meta.value("pages").toInt();
    const int permille = meta.value("permille").toInt();
    const bool paged = meta.value("paged").toBool();
    const QString edge = meta.value("edge").toString();
    const bool isOpenReady = meta.value("isOpenReady").toBool();

    m_anchor = core::makeAnchor(utf8(chapterHref), spineIndex, legacyOffset,
                                utf8(snippet), utf8(contentHash));
    m_hasBbifAnchor = isBook;
    if (isBook) {
        m_bbifAnchor = core::makeBbifAnchor(utf8(generation), utf8(chapterHref), spineIndex,
                                            blockId, codepointOffset, utf8(snippet),
                                            utf8(contentHash));
    } else {
        m_bbifAnchor = core::BbifAnchor();
    }
#ifdef BR_DEVTOOLS
    const bool damaged = meta.value("damaged", true).toBool();
    // The sample completes with the frame that answers this very input and is on the display.
    const qint64 latency = m_latency.visible(meta.value("inputTag").toInt(), m_clock.elapsed());
    recordFrameDiagnostics(meta, damaged && m_presentMs >= 0, m_presentMs, latency);
#endif
    // Only now: a tap means a link of the page the user sees, not of one still on its way.
    m_linkBoxes = linkBoxesFromMeta(meta.value("links").toList());
    if (isOpenReady) {
        emit ready(pages);
    }
    emit moved(page, pages, permille, paged, edge);
    if (isBook) {
        // Pure arithmetic on numbers already at hand; -1 when the book total is not known.
        emit bookMoved(m_progress.bookPermille(spineIndex, permille), spineIndex);
    }
    emit progressChanged(permille / 10);
}

bool NativeReaderViewport::hasLinkAt(int x, int y) const
{
    return m_pageReady && core::findLinkBox(m_linkBoxes, x, y, core::kLinkTouchSlopPx) >= 0;
}

bool NativeReaderViewport::followLinkAt(int x, int y)
{
    const int index = m_pageReady
        ? core::findLinkBox(m_linkBoxes, x, y, core::kLinkTouchSlopPx) : -1;
    if (index < 0) {
        return false;
    }
    // A copy: the receiver opens the target, which drops the boxes of this page.
    const core::LinkBox box = m_linkBoxes[static_cast<std::size_t>(index)];
    emit linkActivated(static_cast<int>(box.chapterIndex), static_cast<qulonglong>(box.blockId),
                       static_cast<qulonglong>(box.codepointOffset));
    return true;
}

void NativeReaderViewport::onOpenFailed(int token, const QString &reason)
{
    if (token != m_token) {
        return;
    }
    m_pageReady = false;
#ifdef BR_DEVTOOLS
    if (m_perfProbe) {
        m_perfProbe->addNativeCount("errors.open_failed", 1);
    }
#endif
    emit openFailed(reason);
}

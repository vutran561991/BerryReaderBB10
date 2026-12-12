#include "cpurendersurface.h"

#include <QtCore/QThread>
#include <bb/cascades/Image>
#include <bb/cascades/ImageView>

CpuRenderSurface::CpuRenderSurface()
    : m_owner(QThread::currentThread())
    , m_paused(false)
    , m_pending(false)
    , m_listener(0)
{
}

CpuRenderSurface::~CpuRenderSurface()
{
}

QString CpuRenderSurface::backendName() const
{
    return "cpu";
}

bool CpuRenderSurface::onOwnerThread(const char *method)
{
    if (QThread::currentThread() == m_owner) {
        return true;
    }
    m_error = QString("%1 called outside the owner thread").arg(method);
    return false;
}

bool CpuRenderSurface::attachControl(bb::cascades::Control *control)
{
    if (!onOwnerThread("attachControl")) {
        return false;
    }
    bb::cascades::ImageView *view = qobject_cast<bb::cascades::ImageView *>(control);
    if (!view) {
        m_error = "attachControl needs an ImageView";
        return false;
    }
    // The ImageView is a Cascades object: it must live on the thread that owns this surface.
    if (view->thread() != m_owner) {
        m_error = "the ImageView belongs to another thread";
        return false;
    }
    m_view = view;
    m_error.clear();
    return true;
}

void CpuRenderSurface::detachControl()
{
    if (!onOwnerThread("detachControl")) {
        return;
    }
    if (m_view) {
        m_view->resetImage();
    }
    m_view = 0;
    m_pending = false;
}

void CpuRenderSurface::releaseBuffers()
{
    if (!onOwnerThread("releaseBuffers")) {
        return;
    }
    // A frame waiting for resume is lost with the buffer; the viewport draws the page again.
    m_canvas = berryreader::core::PixelCanvas();
    m_frame = bb::ImageData();
    m_pending = false;
}

bool CpuRenderSurface::resize(int width, int height)
{
    if (!onOwnerThread("resize")) {
        return false;
    }
    if (width < 1 || height < 1 || width > kMaxSurfaceSide || height > kMaxSurfaceSide) {
        m_error = QString("frame size %1x%2 outside 1..%3").arg(width).arg(height).arg(kMaxSurfaceSide);
        return false;
    }
    if (m_frame.isValid() && m_frame.width() == width && m_frame.height() == height) {
        return true;
    }
    m_canvas = berryreader::core::PixelCanvas();
    m_frame = bb::ImageData(bb::PixelFormat::RGBA_Premultiplied, width, height);
    if (!m_frame.isValid() || !m_frame.pixels()) {
        m_frame = bb::ImageData();
        m_error = QString("cannot allocate a %1x%2 frame").arg(width).arg(height);
        return false;
    }
    m_canvas = berryreader::core::PixelCanvas(m_frame.pixels(), width, height, m_frame.bytesPerLine());
    m_error.clear();
    return true;
}

berryreader::core::PixelCanvas *CpuRenderSurface::beginFrame()
{
    if (!onOwnerThread("beginFrame") || !m_canvas.isValid()) {
        return 0;
    }
    return &m_canvas;
}

berryreader::core::PresentOutcome CpuRenderSurface::presentFrame()
{
    using berryreader::core::kPresentFailed;
    using berryreader::core::kPresentShown;
    using berryreader::core::kPresentWaiting;
    if (!onOwnerThread("presentFrame")) {
        return kPresentFailed;
    }
    if (!m_canvas.isValid()) {
        m_error = "no frame (resize first)";
        return kPresentFailed;
    }
    if (m_paused) {
        // Accepted, not shown: the caller must not treat the page as seen before the resume.
        m_pending = true;
        return kPresentWaiting;
    }
    if (!m_view) {
        m_error = "not attached";
        return kPresentFailed;
    }
    // Image(ImageData) copies the pixels, so the frame stays ours to draw into.
    m_view->setImage(bb::cascades::Image(m_frame));
    m_pending = false;
    return kPresentShown;
}

void CpuRenderSurface::setPaused(bool paused)
{
    if (!onOwnerThread("setPaused") || paused == m_paused) {
        return;
    }
    m_paused = paused;
    if (!paused && m_pending && m_view) {
        if (presentFrame() == berryreader::core::kPresentShown && m_listener) {
            m_listener->onWaitingFrameShown();
        }
    }
}

QString CpuRenderSurface::lastError() const
{
    return m_error;
}

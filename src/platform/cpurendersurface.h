#ifndef BERRYREADER_PLATFORM_CPURENDERSURFACE_H
#define BERRYREADER_PLATFORM_CPURENDERSURFACE_H

#include <QtCore/QPointer>
#include <bb/ImageData>

#include "core/pixelcanvas.h"
#include "irendersurface.h"

class QThread;

namespace bb {
namespace cascades {
class ImageView;
}
}

/**
 * The `cpu` render surface (the safe default): the frame is a
 * bb::ImageData in bb::PixelFormat::RGBA_Premultiplied, and presentFrame() hands a copy to a
 * bb::cascades::ImageView (bb::cascades::Image copies ImageData on creation, so the frame
 * can be drawn again at once). No EGL context, so nothing is lost on background or
 * orientation changes, and the system screenshot sees the page like any image.
 *
 * Without an attached ImageView the surface still draws (off screen), which the debug
 * self-test uses; presentFrame() then fails with "not attached".
 * Thread rules: see IRenderSurface (owner thread = creating thread).
 */
class CpuRenderSurface : public IRenderSurface
{
public:
    CpuRenderSurface();
    ~CpuRenderSurface();

    QString backendName() const;
    bool attachControl(bb::cascades::Control *control);
    void detachControl();
    bool resize(int width, int height);
    berryreader::core::PixelCanvas *beginFrame();
    berryreader::core::PresentOutcome presentFrame();
    void setListener(IRenderSurfaceListener *listener) { m_listener = listener; }
    bool hasWaitingFrame() const { return m_pending; }
    /** True while an ImageView is attached (cleared again by detachControl()). */
    bool isAttached() const { return !m_view.isNull(); }
    void setPaused(bool paused);
    QString lastError() const;
    void releaseBuffers();

private:
    CpuRenderSurface(const CpuRenderSurface &);
    CpuRenderSurface &operator=(const CpuRenderSurface &);

    /** False (and sets the error) when called from another thread than the owner. */
    bool onOwnerThread(const char *method);

    QThread *m_owner;
    QPointer<bb::cascades::ImageView> m_view;
    bb::ImageData m_frame;
    berryreader::core::PixelCanvas m_canvas;
    bool m_paused;
    bool m_pending;
    IRenderSurfaceListener *m_listener;
    QString m_error;
};

#endif

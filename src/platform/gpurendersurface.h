#ifndef BERRYREADER_PLATFORM_GPURENDERSURFACE_H
#define BERRYREADER_PLATFORM_GPURENDERSURFACE_H

#include <vector>

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <screen/screen.h>

#include "core/pixelcanvas.h"
#include "irendersurface.h"

class QThread;

namespace bb {
namespace cascades {
class ForeignWindowControl;
}
}

/**
 * The `gpu` render surface (opt-in): a QNX Screen child window joined to the
 * application's window group and shown by a bb::cascades::ForeignWindowControl (window
 * group + window ID, Cascades 1.3), drawn with EGL 1.4 + OpenGL ES 2.0.
 *
 * The surface presents the CPU-composed frame as one textured quad (one texture upload per
 * presented frame, nothing per idle frame). Drawing glyphs from a GPU glyph atlas
 * (core::ShelfGlyphAtlas) is later work.
 *
 * EGL ownership: the context belongs to the owner thread (the thread that created the
 * surface, the UI thread when attached to a control). It is made current only inside
 * presentFrame() and released again before it returns, so no other thread ever sees it
 * current. eglTerminate is never called: the default display is shared with Cascades.
 * Window attach/detach and background/foreground are not verified on hardware yet;
 * the CPU surface stays the default.
 */
class GpuRenderSurface : public QObject, public IRenderSurface
{
    Q_OBJECT
public:
    explicit GpuRenderSurface(QObject *parent = 0);
    ~GpuRenderSurface();

    QString backendName() const;
    bool attachControl(bb::cascades::Control *control);
    void detachControl();
    bool resize(int width, int height);
    berryreader::core::PixelCanvas *beginFrame();
    berryreader::core::PresentOutcome presentFrame();
    void setListener(IRenderSurfaceListener *listener) { m_listener = listener; }
    bool hasWaitingFrame() const { return m_pending; }
    void setPaused(bool paused);
    QString lastError() const;

    /** True after the ForeignWindowControl reported the window as attached. */
    bool isBoundToWindow() const { return m_bound; }

    /**
     * Checks, without creating a window, that a Screen context opens and that the EGL default
     * display offers an OpenGL ES 2 window configuration. Any thread; used by the self-test.
     * @param details receives the EGL version/vendor or the failure
     * @return true when both are available
     */
    static bool probeDisplay(QString *details);

private Q_SLOTS:
    void onWindowAttached(screen_window_t window, const QString &group, const QString &id);
    void onWindowDetached();

private:
    bool onOwnerThread(const char *method);
    bool createDisplay();
    bool createGlObjects();
    void destroyDisplay();
    bool fail(const QString &message);

    QThread *m_owner;
    QPointer<bb::cascades::ForeignWindowControl> m_control;
    QString m_group;
    QString m_windowId;
    screen_context_t m_screen;
    screen_window_t m_window;
    EGLDisplay m_display;
    EGLContext m_context;
    EGLSurface m_surface;
    GLuint m_program;
    GLuint m_texture;
    bool m_textureSized;
    int m_width;
    int m_height;
    std::vector<unsigned char> m_pixels;
    berryreader::core::PixelCanvas m_canvas;
    bool m_paused;
    bool m_pending;
    bool m_bound;
    IRenderSurfaceListener *m_listener;
    QString m_error;
};

#endif

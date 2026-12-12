#ifndef BERRYREADER_PLATFORM_IRENDERSURFACE_H
#define BERRYREADER_PLATFORM_IRENDERSURFACE_H

#include <QtCore/QString>

#include "core/framestate.h"

namespace bb {
namespace cascades {
class Control;
}
}

namespace berryreader {
namespace core {
class PixelCanvas;
}
}

/**
 * Where the native reader shows a page. Two backends, chosen by
 * the preference `reader.nativeSurface`:
 *  - `cpu` (default): CpuRenderSurface, a bb::ImageData shown in an ImageView;
 *  - `gpu`: GpuRenderSurface, a Screen child window with EGL 1.4 / GLES 2.0 shown in a
 *    ForeignWindowControl.
 *
 * A frame is drawn on the CPU into the canvas returned by beginFrame() (premultiplied RGBA)
 * and handed to the display by presentFrame(). Render on demand: nothing is drawn or
 * presented unless the caller asks, so a static page costs nothing.
 *
 * Thread rules: every method is called on the surface's owner thread (the thread that
 * created it). A surface attached to a Cascades control must be owned by the UI thread,
 * like the control. Implementations refuse calls from another thread (lastError()).
 */
/**
 * Told by a surface when a frame it had accepted while it could not show it (paused, window not
 * attached yet) is on the display after all. Called on the owner thread.
 */
class IRenderSurfaceListener
{
public:
    virtual ~IRenderSurfaceListener() {}
    virtual void onWaitingFrameShown() = 0;
};

class IRenderSurface
{
public:
    virtual ~IRenderSurface() {}

    /** Who is told when a waiting frame appears (0 for nobody). The surface does not own it. */
    virtual void setListener(IRenderSurfaceListener *listener) = 0;

    /** "cpu" or "gpu" (the value of the `reader.nativeSurface` preference). */
    virtual QString backendName() const = 0;

    /**
     * Binds the surface to its Cascades control (ImageView for `cpu`, ForeignWindowControl
     * for `gpu`). The control stays owned by QML/Cascades.
     * @return false when the control has the wrong type or the display could not be set up
     */
    virtual bool attachControl(bb::cascades::Control *control) = 0;

    /** Releases the control and every display resource (window, EGL surface). */
    virtual void detachControl() = 0;

    /**
     * Sets the frame size in pixels and reallocates the frame buffer.
     * @return false for sizes outside 1..kMaxSurfaceSide or when memory is not available
     */
    virtual bool resize(int width, int height) = 0;

    /**
     * The frame to draw into, valid until the next resize() or detachControl(). Its content is
     * the previous frame (draw everything that changed).
     * @return 0 before a successful resize()
     */
    virtual berryreader::core::PixelCanvas *beginFrame() = 0;

    /**
     * Shows the frame. While paused it only remembers that a frame is waiting, which is shown
     * on resume (the listener is told then).
     * @return kPresentShown when the frame is on the display, kPresentWaiting when it was
     *         accepted but is not visible yet, kPresentFailed when nothing could be shown (see
     *         lastError()). Only kPresentShown means the reader may treat the page as seen.
     */
    virtual berryreader::core::PresentOutcome presentFrame() = 0;

    /** A frame was accepted and is waiting to be shown (paused or not bound to a window yet). */
    virtual bool hasWaitingFrame() const = 0;

    /** Pauses or resumes presenting (application background/foreground, page hidden). */
    virtual void setPaused(bool paused) = 0;

    /** The reason of the last failure, in English for the log. */
    virtual QString lastError() const = 0;

    /**
     * Frees the CPU-side frame buffer (low memory, book closed). The control keeps
     * showing what it has; the next resize() allocates the buffer again. The default does nothing:
     * a backend whose buffer is tied to display resources (the EGL window of `gpu`) keeps it
     * until the Passport device pass has verified that releasing it is safe.
     */
    virtual void releaseBuffers() {}
};

/**
 * Largest frame side either surface accepts: the Passport screen is 1440 x 1440; 2048 leaves
 * room for other devices while bounding one frame to 16 MiB of RGBA.
 */
const int kMaxSurfaceSide = 2048;

#endif

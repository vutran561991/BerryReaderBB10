#ifndef BERRYREADER_PLATFORM_STYLEPREVIEW_H
#define BERRYREADER_PLATFORM_STYLEPREVIEW_H

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include "cpurendersurface.h"

class IReaderViewport;

/**
 * Where a style preview frame is shown (QML context object `stylePreview`):
 * its own CpuRenderSurface bound to the ImageView of the Typography or Paper Sheet, never the
 * surface of the reading page. ReaderSettings::previewStyle() asks the engine for a frame through
 * IReaderViewport::renderStylePreview(); the answer arrives here and is copied into the Sheet's
 * ImageView. One frame at most is held (bounded by size(), at most 1 MiB), and it is released by
 * release() when the Sheet closes or the preview is cancelled.
 *
 * There is one surface and one ImageView attached at a time: attach() drops the previous
 * ImageView first, so the Sheet root and a pushed page hand the surface over by calling attach()
 * on the one that is on top. The frame size follows the laid-out ImageView (requestFrameSize):
 * the same aspect as the frame, scaled down uniformly to fit 1024 per side and 1 MiB, never
 * stretched and never raised above those limits. The ImageView shows the frame with AspectFit,
 * so a scaled frame is a sample of the style, not a 1:1 image of the reading page.
 *
 * UI thread only (the surface and the ImageView belong to it).
 */
class StylePreview : public QObject
{
    Q_OBJECT

public:
    /** Default frame size (560 x 240 = 525 KB of pixels). */
    static const int kDefaultWidth = 560;
    static const int kDefaultHeight = 240;

    /** @param viewport the reader whose engine paints the preview (not owned; may be null) */
    explicit StylePreview(IReaderViewport *viewport, QObject *parent = 0);
    ~StylePreview();

    /** Binds the ImageView of the Sheet (a bb::cascades::ImageView); another type is refused. */
    Q_INVOKABLE void attach(QObject *imageView);
    /** Releases the ImageView and the frame buffer (safe without an attach). */
    Q_INVOKABLE void detach();
    /**
     * Size of the preview frame in pixels; each side is clamped to 64..1024 and the frame to
     * 1 MiB of pixels (the engine applies the same bounds). Takes effect with the next preview.
     */
    Q_INVOKABLE void setSize(int width, int height);
    /** Frees the frame buffer; the ImageView keeps showing what it has. Safe at any time. */
    Q_INVOKABLE void release();
    /**
     * Size of the laid-out preview frame in pixels. 0 or negative values and a frame whose scaled
     * side would fall under 64 are ignored. The size becomes the request size with the same
     * aspect, scaled uniformly into the limits. With `immediate` false the change is coalesced
     * (one single-shot timer, newest wins) and changes under kMinChangePx on both sides are
     * dropped; frameSizeChanged() tells the Sheet to ask for a new preview. With `immediate`
     * true (the Sheet attaches the frame) it applies at once and emits nothing.
     */
    Q_INVOKABLE void requestFrameSize(int width, int height, bool immediate);

    /** Requested frame size (what previewStyle() asks the engine for). */
    int width() const { return m_width; }
    int height() const { return m_height; }

    /** Smallest change of the laid-out frame (pixels, either side) that asks for a new size. */
    static const int kMinChangePx = 8;
    /** Delay that coalesces layout-driven size requests (milliseconds). */
    static const int kCoalesceMs = 120;

Q_SIGNALS:
    /** A new preview frame is on the ImageView. */
    void updated();
    /** The request size changed after a coalesced layout update: draw the preview again. */
    void frameSizeChanged();

private Q_SLOTS:
    void applyPendingFrame();
    void onRendered(int serial, const QByteArray &rgbaPixels, int width, int height);

private:
    Q_DISABLE_COPY(StylePreview)

    CpuRenderSurface m_surface;
    int m_width;
    int m_height;
    QTimer m_coalesce;
    int m_pendingWidth;
    int m_pendingHeight;

    /** Applies the fitted size; false when ignored (too small, or a drift unless `force`). */
    bool applyFrame(int width, int height, bool force);
};

#endif

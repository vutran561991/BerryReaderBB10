#include "stylepreview.h"

#include <bb/cascades/Control>
#include <QtCore/QDebug>
#include <cmath>

#include "core/pixelcanvas.h"
#include "ireaderviewport.h"

namespace {

const int kMinSide = 64;
const int kMaxSide = 1024;
const int kMaxBytes = 1024 * 1024;

/**
 * The largest size with the aspect of width x height inside kMaxSide per side and kMaxBytes.
 * Only ever scales down (factor <= 1). Returns false when a side would fall under kMinSide.
 */
bool fitFrame(int width, int height, int *outWidth, int *outHeight)
{
    double scale = 1.0;
    if (width > kMaxSide) {
        scale = double(kMaxSide) / width;
    }
    if (height > kMaxSide && double(kMaxSide) / height < scale) {
        scale = double(kMaxSide) / height;
    }
    const double bytes = double(width) * height * 4.0;
    if (bytes * scale * scale > kMaxBytes) {
        scale = std::sqrt(double(kMaxBytes) / bytes);
    }
    int w = int(width * scale);    // truncation keeps the frame inside the limits
    int h = int(height * scale);
    if (w < kMinSide || h < kMinSide || w > kMaxSide || h > kMaxSide || w * h * 4 > kMaxBytes) {
        return false;
    }
    *outWidth = w;
    *outHeight = h;
    return true;
}

} // namespace

StylePreview::StylePreview(IReaderViewport *viewport, QObject *parent)
    : QObject(parent)
    , m_width(kDefaultWidth)
    , m_height(kDefaultHeight)
    , m_pendingWidth(0)
    , m_pendingHeight(0)
{
    m_coalesce.setSingleShot(true);
    m_coalesce.setInterval(kCoalesceMs);
    connect(&m_coalesce, SIGNAL(timeout()), this, SLOT(applyPendingFrame()));
    QObject *source = viewport ? viewport->asQObject() : 0;
    if (source) {
        connect(source, SIGNAL(stylePreviewRendered(int, QByteArray, int, int)),
                this, SLOT(onRendered(int, QByteArray, int, int)));
    }
}

StylePreview::~StylePreview()
{
    m_surface.detachControl();
}

void StylePreview::attach(QObject *imageView)
{
    bb::cascades::Control *control = qobject_cast<bb::cascades::Control *>(imageView);
    if (!control) {
        qWarning() << "[preview] attach refused: not a Cascades control";
        return;
    }
    // One ImageView at a time: the previous one is cleared before the new one is bound.
    m_surface.detachControl();
    if (!m_surface.attachControl(control)) {
        qWarning() << "[preview] attach failed:" << m_surface.lastError();
    }
}

void StylePreview::detach()
{
    m_coalesce.stop();
    m_surface.detachControl();
    m_surface.releaseBuffers();
}

void StylePreview::setSize(int width, int height)
{
    int w = width < kMinSide ? kMinSide : (width > kMaxSide ? kMaxSide : width);
    int h = height < kMinSide ? kMinSide : (height > kMaxSide ? kMaxSide : height);
    const int maxH = kMaxBytes / (w * 4);
    if (h > maxH) {
        h = maxH < kMinSide ? kMinSide : maxH;
    }
    m_width = w;
    m_height = h;
}

bool StylePreview::applyFrame(int width, int height, bool force)
{
    int w = 0;
    int h = 0;
    if (!fitFrame(width, height, &w, &h)) {
        return false;
    }
    const int dw = w > m_width ? w - m_width : m_width - w;
    const int dh = h > m_height ? h - m_height : m_height - h;
    // Small drifts are dropped without moving the stored size, so many of them cannot add up.
    if (!force && dw < kMinChangePx && dh < kMinChangePx) {
        return false;
    }
    m_width = w;
    m_height = h;
#ifdef BR_DEVTOOLS
    // Numbers only: the laid-out frame, the request size and its bytes (limit 1 MiB).
    qDebug() << "[preview] frame" << width << "x" << height << "request" << w << "x" << h
             << "bytes" << w * h * 4;
#endif
    return true;
}

void StylePreview::requestFrameSize(int width, int height, bool immediate)
{
    if (width <= 0 || height <= 0) {
        return;   // not laid out yet
    }
    if (immediate) {
        m_coalesce.stop();
        applyFrame(width, height, true);
        return;
    }
    m_pendingWidth = width;
    m_pendingHeight = height;
    m_coalesce.start();   // restarts: only the newest size is applied
}

void StylePreview::applyPendingFrame()
{
    if (applyFrame(m_pendingWidth, m_pendingHeight, false)) {
        emit frameSizeChanged();
    }
}

void StylePreview::release()
{
    m_surface.releaseBuffers();
}

void StylePreview::onRendered(int serial, const QByteArray &rgbaPixels, int width, int height)
{
    Q_UNUSED(serial);   // the viewport only forwards the newest request
    // A late render after detach, suspend or release must not re-allocate the buffer.
    if (!m_surface.isAttached()) {
        return;
    }
    if (width <= 0 || height <= 0 || rgbaPixels.size() < width * height * 4) {
        return;
    }
    if (!m_surface.resize(width, height)) {
        return;
    }
    berryreader::core::PixelCanvas *canvas = m_surface.beginFrame();
    if (!canvas || !canvas->isValid()) {
        return;
    }
    canvas->copyPremultipliedRgba(reinterpret_cast<const unsigned char *>(rgbaPixels.constData()),
                                  width, height, width * 4);
    m_surface.presentFrame();
    emit updated();
}

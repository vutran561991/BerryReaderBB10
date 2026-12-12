#include "imagedecoder.h"

#include <QtCore/QSize>
#include <QtGui/QImageReader>

#include <cmath>

#include "core/sanitizepolicy.h"
#include "sessiontoken.h"

namespace {

void setError(QString *error, const char *text)
{
    if (error) {
        *error = QString::fromLatin1(text);
    }
}

bool cancelled(const SessionToken *session, int ticket)
{
    return session != 0 && !session->isCurrent(ticket);
}

} // namespace

bool ImageDecoder::boundedSize(int targetWidth, int targetHeight, qint64 maxBytes,
                               int *outWidth, int *outHeight)
{
    if (targetWidth <= 0 || targetHeight <= 0 || maxBytes < 4) {
        return false;
    }
    const qint64 maxPixels = maxBytes / 4;
    qint64 w = targetWidth;
    qint64 h = targetHeight;
    if (w * h > maxPixels) {
        const double factor = std::sqrt(static_cast<double>(maxPixels) /
                                        (static_cast<double>(w) * static_cast<double>(h)));
        w = static_cast<qint64>(static_cast<double>(w) * factor);
        h = static_cast<qint64>(static_cast<double>(h) * factor);
        if (w < 1) {
            w = 1;
        }
        if (h < 1) {
            h = 1;
        }
        // Rounding up of one side can still overshoot by a few pixels: trim the longer side.
        while (w * h > maxPixels && (w > 1 || h > 1)) {
            if (w >= h && w > 1) {
                --w;
            } else {
                --h;
            }
        }
    }
    *outWidth = static_cast<int>(w);
    *outHeight = static_cast<int>(h);
    return true;
}

bool ImageDecoder::decodeScaled(const QString &path, int targetWidth, int targetHeight,
                                qint64 maxBytes, const SessionToken *session, int ticket,
                                QImage *image, QString *error)
{
    if (cancelled(session, ticket)) {
        setError(error, "cancelled");
        return false;
    }
    int w = 0;
    int h = 0;
    if (path.isEmpty() || !boundedSize(targetWidth, targetHeight, maxBytes, &w, &h)) {
        setError(error, "bad request");
        return false;
    }
    QImageReader reader(path);
    const QSize src = reader.size();
    if (!src.isValid() || src.width() > kMaxSourceSide || src.height() > kMaxSourceSide) {
        setError(error, "source size not readable or too large");
        return false;
    }
    const qint64 srcPixels = static_cast<qint64>(src.width()) * src.height();
    if (srcPixels > static_cast<qint64>(berryreader::core::kMaxContentImagePixels)) {
        setError(error, "source over the pixel limit");
        return false;
    }
    // Qt's JPEG plugin decodes straight to a reduced size (libjpeg DCT scaling); other formats
    // decode in full first, so a big one would spend more than the image budget in one go.
    const bool scalesInCodec = reader.format().toLower() == "jpeg";
    if (!scalesInCodec && srcPixels > kMaxFullDecodePixels) {
        setError(error, "source too large to decode in full");
        return false;
    }
    if (cancelled(session, ticket)) {
        setError(error, "cancelled");
        return false;
    }
    reader.setScaledSize(QSize(w, h));
    QImage decoded = reader.read();
    if (decoded.isNull()) {
        setError(error, "decode failed");
        return false;
    }
    if (cancelled(session, ticket)) {
        setError(error, "cancelled");
        return false;
    }
    *image = decoded;
    return true;
}

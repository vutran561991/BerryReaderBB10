#include "coverwriter.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>

namespace {

/** JPEG has no alpha channel: flatten onto white so transparent areas are not black. */
QImage flattened(const QImage &image)
{
    if (!image.hasAlphaChannel()) {
        return image;
    }
    QImage flat(image.size(), QImage::Format_RGB32);
    flat.fill(0xffffffffu);
    QPainter painter(&flat);
    painter.drawImage(0, 0, image);
    painter.end();
    return flat;
}

void removeBoth(const QString &coverFile, const QString &thumbFile)
{
    QFile::remove(coverFile);
    QFile::remove(thumbFile);
}

} // namespace

bool CoverWriter::write(const QString &imageFile, const QString &coverFile,
                        const QString &thumbFile, QString *error, const QByteArray &format)
{
    if (coverFile.isEmpty() || thumbFile.isEmpty()) {
        *error = "no cover target path";
        return false;
    }
    QImageReader reader(imageFile, format);
    if (!format.isEmpty()) {
        // Decode with the handler of the checked format only.
        reader.setAutoDetectImageFormat(false);
    }
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        *error = "the cover image header cannot be read: " + reader.errorString();
        return false;
    }
    if (static_cast<qint64>(size.width()) * size.height() > kMaxSourcePixels) {
        *error = QString("the cover image is too large (%1 x %2)").arg(size.width()).arg(size.height());
        return false;
    }
    QSize target = size;
    if (size.width() > kCoverMaxEdge || size.height() > kCoverMaxEdge) {
        target.scale(kCoverMaxEdge, kCoverMaxEdge, Qt::KeepAspectRatio);
    }
    reader.setScaledSize(target);
    const QImage decoded = reader.read();
    if (decoded.isNull()) {
        *error = "the cover image cannot be decoded: " + reader.errorString();
        return false;
    }
    const QImage cover = flattened(decoded);

    QImage thumb = cover;
    if (cover.width() > kThumbWidth || cover.height() > kThumbHeight) {
        thumb = cover.scaled(kThumbWidth, kThumbHeight, Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    }

    if (!QDir().mkpath(QFileInfo(coverFile).path())) {
        *error = "cannot create the cover folder";
        return false;
    }
    if (!cover.save(coverFile, "JPEG", kJpegQuality) ||
        !thumb.save(thumbFile, "JPEG", kJpegQuality)) {
        removeBoth(coverFile, thumbFile);
        *error = "cannot write the cover files (is the JPEG image plugin available?)";
        return false;
    }
    return true;
}

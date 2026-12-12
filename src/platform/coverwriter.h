#ifndef BERRYREADER_PLATFORM_COVERWRITER_H
#define BERRYREADER_PLATFORM_COVERWRITER_H

#include <QtCore/QByteArray>
#include <QtCore/QString>

/**
 * Writes the cover files of a book from an embedded cover image:
 * `cover.jpg` (at most 1024 px on the long edge) and `thumb.jpg` (at most 200 x 300 px, for
 * the library grid). The source image is untrusted:
 *  - its size is read from the header first, and an image over kMaxSourcePixels is refused
 *    before any pixel is decoded;
 *  - it is decoded once with QImageReader::setScaledSize, so a large JPEG never exists in
 *    memory at full size (a PNG or GIF is decoded whole by Qt, hence the pixel limit);
 *  - the thumbnail is scaled from that decoded image, so the file is decoded only once;
 *  - nothing is upscaled, and transparency is flattened onto white because JPEG has none.
 * On any failure no file is left behind. Uses QImage only (no QPixmap), so it is safe on a
 * worker thread. It never looks at `cover_source`: the caller must not call it for a cover
 * the user chose.
 */
class CoverWriter
{
public:
    /** Longest edge of cover.jpg. */
    static const int kCoverMaxEdge = 1024;
    /** Bounding box of thumb.jpg. */
    static const int kThumbWidth = 200;
    static const int kThumbHeight = 300;
    /** Largest source image accepted, in pixels [GUESS: 16 MP; tune on the device]. */
    static const int kMaxSourcePixels = 16 * 1000 * 1000;
    static const int kJpegQuality = 85;

    /**
     * @param imageFile source image (JPEG, PNG or GIF)
     * @param coverFile target for cover.jpg; its folder is created
     * @param thumbFile target for thumb.jpg
     * @param error     English detail for the log on failure
     * @param format    the image format the caller already checked ("jpeg", "png" or "gif", as
     *                  QImageReader names it): the file is then decoded as that format only, with
     *                  format detection off, so the decoder is the one that was checked. Empty:
     *                  QImageReader detects the format (embedded covers).
     * @return true when both files were written
     */
    static bool write(const QString &imageFile, const QString &coverFile,
                      const QString &thumbFile, QString *error,
                      const QByteArray &format = QByteArray());
};

#endif

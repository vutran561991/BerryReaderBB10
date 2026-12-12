#ifndef BERRYREADER_PLATFORM_IMAGEDECODER_H
#define BERRYREADER_PLATFORM_IMAGEDECODER_H

#include <QtCore/QString>
#include <QtGui/QImage>

class SessionToken;

/**
 * Bounded decoder for the illustrations of a BBIF generation. Runs on the
 * engine's worker thread, never the UI thread.
 *
 * Bounds, in this order, before any pixel is decoded:
 *  - the source header must be readable and no side may exceed kMaxSourceSide;
 *  - the source may not exceed core::kMaxContentImagePixels (the importer already enforces it);
 *  - a source with more pixels than kMaxFullDecodePixels is only accepted when its format can
 *    be decoded at a reduced size by the codec itself (JPEG); other formats (PNG, GIF) must
 *    decode in full, so a big one is refused (the page shows a placeholder box instead);
 *  - the decoded size is the requested size, shrunk (keeping the aspect ratio) so it never
 *    exceeds `maxBytes` of RGBA.
 * Cover and library-grid thumbnails are not decoded here: they stay on their own path.
 */
class ImageDecoder
{
public:
    /** Largest accepted source side in pixels. */
    static const int kMaxSourceSide = 4096;
    /** Largest source (pixels) that is decoded in full: 4 Mpx is 16 MiB of RGBA. */
    static const int kMaxFullDecodePixels = 4 * 1000 * 1000;

    /**
     * Decodes `path` scaled to about `targetWidth` x `targetHeight`.
     *
     * Use a larger target (and `maxBytes`) for an explicit zoom: the same call is the bounded
     * high-resolution reload, it never decodes more than `maxBytes`.
     *
     * @param path         validated file inside `<generation>/resources/` (BbifStore::resourceFilePath)
     * @param targetWidth  wanted width in pixels (> 0)
     * @param targetHeight wanted height in pixels (> 0)
     * @param maxBytes     cap on the decoded image (width * height * 4)
     * @param session      optional; the job is abandoned when `ticket` is no longer current
     * @param ticket       session ticket the job was queued with
     * @param image        receives the decoded image on success
     * @param error        optional short English reason for the log; never contains book text
     * @return false when refused, cancelled, unreadable or `maxBytes` is below one pixel row
     */
    static bool decodeScaled(const QString &path, int targetWidth, int targetHeight,
                             qint64 maxBytes, const SessionToken *session, int ticket,
                             QImage *image, QString *error = 0);

    /**
     * The size decodeScaled() would decode to: the target, shrunk to fit `maxBytes` of RGBA
     * (aspect ratio kept, at least 1x1). Pure arithmetic, exposed for tests and the budget.
     * @return false when the target is not positive or `maxBytes` is below 4
     */
    static bool boundedSize(int targetWidth, int targetHeight, qint64 maxBytes,
                            int *outWidth, int *outHeight);
};

#endif

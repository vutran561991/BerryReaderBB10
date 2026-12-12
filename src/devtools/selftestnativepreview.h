#ifndef BERRYREADER_DEVTOOLS_SELFTESTNATIVEPREVIEW_H
#define BERRYREADER_DEVTOOLS_SELFTESTNATIVEPREVIEW_H

// Debug builds only (BR_DEVTOOLS). Part of the "cache-lifecycle" self-test.

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

/** Collects what one NativeReaderEngine emits (frames and style preview frames). */
class PreviewProbe : public QObject
{
    Q_OBJECT

public:
    PreviewProbe() : previews(0), previewSerial(0), previewWidth(0), previewHeight(0), frames(0) {}

    int previews;            ///< stylePreviewRendered() count
    int previewSerial;
    int previewWidth;
    int previewHeight;
    QByteArray previewPixels;
    int frames;              ///< frameRendered() count
    QByteArray framePixels;  ///< pixels of the newest page frame
    QVariantMap frameMeta;   ///< meta of the newest page frame

public Q_SLOTS:
    void onPreview(int serial, const QByteArray &pixels, int width, int height)
    {
        ++previews;
        previewSerial = serial;
        previewWidth = width;
        previewHeight = height;
        previewPixels = pixels;
    }
    void onFrame(int, const QByteArray &pixels, const QVariantMap &meta)
    {
        ++frames;
        framePixels = pixels;
        frameMeta = meta;
    }
};

/**
 * Style preview of the engine: a draft renders a bounded frame (at most 1 MiB,
 * even for an oversized request), a different paper and spacing give a different frame, an
 * obsolete or cancelled request emits nothing, it also works with no book open, and while the
 * sample page is open the page frame, its position and the live cache budgets are exactly the
 * same before and after (the preview never touches the live viewport state).
 * @param root a scratch storage root
 * @param notes receives one line on success
 * @return an empty string when everything holds, otherwise what did not
 */
QString checkStylePreview(const QString &root, QStringList *notes);

#endif

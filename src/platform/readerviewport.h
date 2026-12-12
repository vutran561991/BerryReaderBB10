#ifndef BERRYREADER_PLATFORM_READERVIEWPORT_H
#define BERRYREADER_PLATFORM_READERVIEWPORT_H

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "ireaderviewport.h"

class NativeReaderViewport;

/**
 * QML-exposed viewport (context property `readerViewport`). The reader is the native C++
 * renderer only (the WebView renderer and its engine setting were removed): this class gives QML
 * and the C++ users one stable surface over NativeReaderViewport.
 *
 * Note for scripts/check-qml.js: every QML-accessed Q_PROPERTY, Q_INVOKABLE, Q_SIGNALS,
 * and Q_SLOTS MUST be declared directly on this header (not only on an inherited base).
 */
class ReaderViewport : public QObject, public IReaderViewport
{
    Q_OBJECT
    /** Active native display backend: "cpu" (default) or "gpu". */
    Q_PROPERTY(QString nativeSurface READ nativeSurface NOTIFY nativeSurfaceChanged)

public:
    explicit ReaderViewport(NativeReaderViewport *nativeViewport, QObject *parent = 0);
    ~ReaderViewport();

    QString nativeSurface() const { return m_nativeSurface; }

    /** Binds the ImageView (cpu) and ForeignWindowControl (gpu) the native renderer shows pages in. */
    Q_INVOKABLE void attachNativeControls(QObject *cpuImageView, QObject *gpuForeignWindow);
    /** Detaches all attached view controls (safe on page destruction). */
    Q_INVOKABLE void detach();

    /** Opens the built-in Vietnamese sample chapter. */
    Q_INVOKABLE void loadSample();
    /** Turns the page or scrolls by ~90% viewport: dir < 0 backwards, otherwise forwards. */
    Q_INVOKABLE void move(int dir);
    /** Continuous vertical scroll delta in pixels (Scroll mode). */
    Q_INVOKABLE void scrollBy(int deltaY);
    /** Jumps to a character/code-point offset in the current chapter. */
    Q_INVOKABLE void goTo(int offset);
    /** Requests the current anchor; answered by anchorReported(). */
    Q_INVOKABLE void requestAnchor();
    /** Switches between Page mode (true) and Scroll mode (false). */
    Q_INVOKABLE void setMode(bool paged);
    /** Re-lays out the current view (e.g. after orientation change) without position drift. */
    Q_INVOKABLE void relayout();
    /** Updates the viewport dimensions in pixels. */
    Q_INVOKABLE void setViewportSize(int width, int height);
    /**
     * Deletes the regenerable layout cache of every book. Runs on the worker
     * thread; answered by layoutCacheCleared(). Bookmarks, reading positions, the books
     * themselves, fonts and covers are not touched.
     */
    Q_INVOKABLE void clearLayoutCache();

    // IReaderViewport C++ API
    QObject *asQObject() { return this; }
    bool hasLinkAt(int x, int y) const;
    bool followLinkAt(int x, int y);
    bool openBbifBook(const QString &bookId, const QString &generation,
                      const QStringList &chapterHrefs, int spineIndex,
                      const berryreader::core::BbifAnchor *restore, bool atEnd,
                      const QString &fragment = QString());
    void setBookProgress(const std::vector<unsigned long> &chapterCodepoints);
    bool goToBbifChapter(int spineIndex, const berryreader::core::BbifAnchor *restore,
                         bool atEnd, const QString &fragment = QString());
    void closeBook();
    void goToFragment(const QString &fragment);
    bool goToAnchor(const berryreader::core::Anchor &target);
    bool goToBbifAnchor(const berryreader::core::BbifAnchor &target);
    void applyStyle(const berryreader::core::ReaderStyle &style);
    void setFont(const berryreader::core::FontSelection &font);
    QString fontConfigKey() const;
    bool pageReady() const;
    void renderStylePreview(const berryreader::core::ReaderStyle &style,
                            const berryreader::core::FontSelection &font, int width, int height);
    void cancelStylePreview();
    void setNativeSurface(const QString &surface);
    void setPerformanceProfile(const QString &profile);
    void setSmoothPageStep(bool on);
    const berryreader::core::Anchor &currentAnchor() const;
    berryreader::core::BbifAnchor currentBbifAnchor() const;
    bool hasBbifAnchor() const;

Q_SIGNALS:
    void nativeSurfaceChanged();
    void ready(int pages);
    void moved(int page, int pages, int permille, bool paged, const QString &edge);
    void progressChanged(int percent);
    /** Whole-book position next to moved(): see IReaderViewport. */
    void bookMoved(int bookPermille, int spineIndex);
    void anchorReported(int offset, const QString &snippet);
    /** A style preview frame (C++ only: StylePreview shows it); see IReaderViewport. */
    void stylePreviewRendered(int serial, const QByteArray &rgbaPixels, int width, int height);
    /** A link of the page was tapped (see IReaderViewport::followLinkAt()). */
    void linkActivated(int chapterIndex, qulonglong blockId, qulonglong codepointOffset);
    void nativeError(const QString &reason);
    /** Answer to clearLayoutCache(): `ok` is false when some folder could not be removed. */
    void layoutCacheCleared(bool ok, int books);
    /** The device is low on memory: the reading position is saved now. */
    void lowMemory();

private:
    Q_DISABLE_COPY(ReaderViewport)

    NativeReaderViewport *m_native;
    QString m_nativeSurface;
};

#endif

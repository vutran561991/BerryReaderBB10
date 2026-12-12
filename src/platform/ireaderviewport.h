#ifndef BERRYREADER_PLATFORM_IREADERVIEWPORT_H
#define BERRYREADER_PLATFORM_IREADERVIEWPORT_H

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <vector>

#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/fontface.h"
#include "core/readercommand.h"

class QObject;

/**
 * Reader viewport facade used by ReadingSession, ReaderSettings, InputController and
 * ControlSettings. The only implementations are ReaderViewport (the QML-exposed facade) and
 * NativeReaderViewport (the native C++ renderer); the WebView renderer no longer exists.
 *
 * The underlying QObject returned by asQObject() emits:
 *  - ready(int pages)
 *  - moved(int page, int pages, int permille, bool paged, QString edge)
 *  - progressChanged(int percent)
 *  - bookMoved(int bookPermille, int spineIndex): emitted at the same commit point as moved(),
 *    carries the whole-book position (0..1000, -1 when the book total is not known, see
 *    setBookProgress()) and the chapter on screen; moved() and progressChanged() stay
 *    chapter-local and unchanged
 *  - anchorReported(int offset, QString snippet)
 *  - linkActivated(int chapterIndex, qulonglong blockId, qulonglong codepointOffset)
 *  - stylePreviewRendered(int serial, QByteArray rgbaPixels, int width, int height): one frame of
 *    renderStylePreview(); only the newest request is answered, a cancelled or replaced one never is
 */
class IReaderViewport
{
public:
    virtual ~IReaderViewport() {}

    /** Underlying QObject for signal/slot connections (always lives on the UI thread). */
    virtual QObject *asQObject() = 0;

    /** Opens the built-in Vietnamese sample chapter. */
    virtual void loadSample() = 0;

    /** Opens a BBIF book at a chapter, optionally restoring a logical position. */
    virtual bool openBbifBook(const QString &bookId, const QString &generation,
                              const QStringList &chapterHrefs, int spineIndex,
                              const berryreader::core::BbifAnchor *restore, bool atEnd,
                              const QString &fragment = QString()) = 0;

    /**
     * Gives the viewport the code points of every chapter of the book about to be opened (spine
     * order, from the BBIF manifest) so it can report bookMoved(). Call before openBbifBook();
     * an empty list turns the whole-book position off. Default: ignored.
     */
    virtual void setBookProgress(const std::vector<unsigned long> &) {}

    /** Switches chapter inside an already-open BBIF book. */
    virtual bool goToBbifChapter(int spineIndex, const berryreader::core::BbifAnchor *restore,
                                 bool atEnd, const QString &fragment = QString()) = 0;

    /** Closes any open library book state and cancels pending off-thread jobs. */
    virtual void closeBook() = 0;

    /** Moves inside the current chapter to `fragment`, or top if empty. */
    virtual void goToFragment(const QString &fragment) = 0;

    /** Moves to a legacy anchor (remapped onto the BBIF content). */
    virtual bool goToAnchor(const berryreader::core::Anchor &target) = 0;

    /** Moves directly to a Schema v2 BBIF anchor without full-book pagination. */
    virtual bool goToBbifAnchor(const berryreader::core::BbifAnchor &target) = 0;

    /** Discrete step: dir < 0 backwards, otherwise forwards (page or 90% viewport scroll). */
    virtual void move(int dir) = 0;
    /** Continuous vertical scroll delta in pixels (Scroll mode). */
    virtual void scrollBy(int deltaY) = 0;
    /** Jumps to a character offset counted from the start of the current chapter. */
    virtual void goTo(int offset) = 0;
    /** Requests the current anchor; answered by anchorReported(). */
    virtual void requestAnchor() = 0;

    /** True when the page on screen has a link at or next to (x, y), in viewport pixels. */
    virtual bool hasLinkAt(int x, int y) const = 0;
    /**
     * Reports the link at (x, y) with linkActivated(); a block of core::kBbifNoBlock means the
     * top of the chapter. The owner of the book (ReadingSession) does the move.
     * @return false when there is no link there
     */
    virtual bool followLinkAt(int x, int y) = 0;

    /** Applies typography and theme settings (theme-only changes never reflow the layout). */
    virtual void applyStyle(const berryreader::core::ReaderStyle &style) = 0;
    /** Applies the resolved reading font selection. */
    virtual void setFont(const berryreader::core::FontSelection &font) = 0;
    /** Returns core::fontConfigKey() of the active layout settings. */
    virtual QString fontConfigKey() const = 0;
    /** Switches between Page mode (true) and Scroll mode (false). */
    virtual void setMode(bool paged) = 0;
    /** True once a page is loaded and ready for commands/bookmarks. */
    virtual bool pageReady() const = 0;
    /** Re-lays out the current view (e.g. on orientation change) without position drift. */
    virtual void relayout() = 0;
    /** Updates viewport pixel dimensions. */
    virtual void setViewportSize(int width, int height) = 0;

    /**
     * Asks for a preview of `style` and `font` on a fixed sample text, answered by
     * stylePreviewRendered(). The preview is a bounded, separate render
     * path: it never changes the page on screen, the reading position or the live caches, and
     * runs at the lowest priority, so a newer request replaces a waiting one and any reader
     * work goes first. `width` and `height` are clamped by the engine (frame at most 1 MiB).
     * Default: no preview.
     */
    virtual void renderStylePreview(const berryreader::core::ReaderStyle &,
                                    const berryreader::core::FontSelection &, int, int) {}
    /** Drops the waiting and running preview; its answer is never delivered. Safe without one. */
    virtual void cancelStylePreview() {}

    /** Selects the display backend ("cpu" | "gpu"). */
    virtual void setNativeSurface(const QString &) {}
    /** Selects the performance profile ("balanced" | "eco"): preload window, queue caps, slide animation. */
    virtual void setPerformanceProfile(const QString &) {}
    /** Animated page step in scroll mode (default off). */
    virtual void setSmoothPageStep(bool) {}

    /** Current legacy anchor (kept so positions stay readable by older rows). */
    virtual const berryreader::core::Anchor &currentAnchor() const = 0;
    /** Current Schema v2 BBIF anchor (valid when hasBbifAnchor() is true). */
    virtual berryreader::core::BbifAnchor currentBbifAnchor() const = 0;
    /** True when the viewport tracks a BBIF logical anchor for the active book. */
    virtual bool hasBbifAnchor() const = 0;
};

#endif

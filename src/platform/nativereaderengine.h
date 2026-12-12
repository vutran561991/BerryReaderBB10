#ifndef BERRYREADER_PLATFORM_NATIVEREADERENGINE_H
#define BERRYREADER_PLATFORM_NATIVEREADERENGINE_H

#include <QtCore/QAtomicInt>
#include <QtCore/QByteArray>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>
#include <QtGui/QImage>

#include <map>
#include <string>
#include <vector>

#include "bbifstore.h"
#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/bbifreader.h"
#include "core/cachebudget.h"
#include "core/chapterskip.h"
#include "core/fontface.h"
#include "core/layoutcodec.h"
#include "core/lrucache.h"
#include "core/paginator.h"
#include "core/readercommand.h"
#include "core/renderscheduler.h"
#include "core/textlayout.h"
#include "core/windowtarget.h"
#include "harfbuzzshaper.h"
#include "icutextanalyzer.h"
#include "layoutdiskcache.h"
#include "storagepaths.h"

class NativeWorkerPool;
class SessionToken;

/**
 * Worker-thread engine for the native C++ reader.
 * Owns HarfBuzzShaper, IcuBidiAnalyzer, IcuLineBreakAnalyzer, BbifStore, core::TextLayout,
 * core::Paginator / core::ScrollWindow, and the three cache tiers charged to one
 * core::CacheBudget (provisional 64 MiB):
 *  - L1: the active laid-out chunk window (m_layoutBlocks, m_pages, scroll window);
 *  - L2: bounded LRU of recently left windows (m_windowCache), glyph bitmaps and scaled images;
 *  - L3: LayoutDiskCache under `library/<id>/cache/layout/`.
 *
 * Thread affinity: lives strictly on NativeReaderViewport's worker QThread; never touches
 * Cascades controls or SQLite directly. Emits queued signals back to NativeReaderViewport
 * with rendered premultiplied RGBA frames and updated logical anchors.
 *
 * Scheduling: when a NativeWorkerPool is set, the engine queues speculative preloads
 * (the next/previous page frame, the next/previous chunk window, the start of the next chapter)
 * after every shown page, as planned by core::planPreload() for the active Eco/Balanced profile.
 * They run only when no visible job waits and stop at their next checkpoint as soon as one
 * arrives. A page whose frame was preloaded is shown without painting again, and a frame
 * identical to the one on screen is not even sent (render on demand).
 *
 * Cancellation: every command carries the session ticket it was queued with. A command whose
 * ticket is no longer current in the shared SessionToken is dropped at entry, and long steps
 * (chunk reads, image decode, painting) re-check it, so a closed or switched book never has its
 * state mutated or a frame emitted by older work.
 */
class NativeReaderEngine : public QObject
{
    Q_OBJECT

public:
    /** Most rasterized glyph bitmaps kept in L2 (the 8 MiB glyph budget usually binds first). */
    static const std::size_t kMaxGlyphCacheEntries = 4096;
    /** Most decoded scaled images kept in L2 (the 16 MiB image budget usually binds first). */
    static const std::size_t kMaxDecodedImages = 16;
    /** Most previously used chunk windows kept in L2. */
    static const std::size_t kMaxCachedWindows = 4;
    /** Largest single decoded illustration: half of the image budget. */
    static const qint64 kMaxSingleImageBytes = 8 * 1024 * 1024;
    /** Style preview (nativereaderpreview.cpp): most pixel bytes of one preview frame (1 MiB). */
    static const int kPreviewMaxBytes = 1024 * 1024;
    /** Style preview: smallest and largest side in pixels (the frame is also capped by bytes). */
    static const int kPreviewMinSide = 64;
    static const int kPreviewMaxSide = 1024;
    /** Style preview: most bytes of glyph bitmaps its private atlas keeps (the rest is drawn once). */
    static const unsigned long long kPreviewMaxGlyphBytes = 512ULL * 1024ULL;

    /**
     * @param storageRoot     app data directory
     * @param bundledFontsDir folder with the bundled fonts
     * @param session         shared session counter owned by NativeReaderViewport (not owned);
     *                        null disables cancellation checks (self-tests)
     */
    NativeReaderEngine(const QString &storageRoot, const QString &bundledFontsDir,
                       const SessionToken *session = 0);
    ~NativeReaderEngine();

    /** Bytes charged to one cache category right now (diagnostics and self-tests). */
    unsigned long long cacheUsedBytes(berryreader::core::CacheCategory category) const;
    /** Cap of one cache category. */
    unsigned long long cacheLimitBytes(berryreader::core::CacheCategory category) const;
    /** Windows currently held in L2. */
    std::size_t cachedWindowCount() const { return m_windowCache.size(); }
    /** L2 window hits, L3 disk hits and L3 rebuilds since construction. */
    unsigned long windowHits() const { return m_windowHits; }
    unsigned long diskHits() const { return m_diskHits; }
    unsigned long diskRebuilds() const { return m_diskRebuilds; }

    /**
     * Gives the engine the pool whose queue it feeds with preloads and whose visiblePending()
     * flag its speculative work polls (not owned; null: no preloading). Set once before the
     * first command, from the thread that owns the pool.
     */
    void setWorkerPool(NativeWorkerPool *pool) { m_pool = pool; }

    /** Frames painted, frames skipped because nothing changed, and preloaded frames shown. */
    unsigned long framesPainted() const { return m_framesPainted; }
    unsigned long framesUnchanged() const { return m_framesUnchanged; }
    unsigned long preloadedFramesUsed() const { return m_preloadFramesUsed; }
    /** Preload jobs that finished their work, and that stopped early (stale or yielding). */
    unsigned long preloadsDone() const { return m_preloadsDone; }
    unsigned long preloadsAborted() const { return m_preloadsAborted; }
    /** Windows laid out ahead of time by preloads. */
    unsigned long preloadedWindows() const { return m_preloadedWindows; }
    /** Page frames waiting in the buffers cache, and their bytes. */
    std::size_t preloadedFrameCount() const { return m_preFrames.size(); }
    unsigned long long preloadedFrameBytes() const { return m_preFrameBytes; }

    /**
     * Makes `serial` the newest style-preview request. Safe from any thread (an atomic): a
     * queued or running preview with another serial stops at its next checkpoint and emits
     * nothing, which is how a cancelled or replaced preview is dropped.
     */
    void setLatestPreviewSerial(int serial) { m_previewSerial.fetchAndStoreOrdered(serial); }

    /** Renders a PageSlice or visible ScrollWindow lines into an RGBA buffer (nativerenderer.cpp). */
    void renderFrame(const std::vector<berryreader::core::LayoutBlock> &blocks,
                     const std::vector<berryreader::core::PageLineSlice> &lines,
                     const berryreader::core::LayoutConfig &config,
                     const berryreader::core::ThemeColors &colors,
                     QByteArray *outPixels);

public Q_SLOTS:
    void openSample(int token);
    void openBook(int token, const QVariantMap &params);
    void goToChapter(int token, const QVariantMap &params);
    void closeBook(int token);
    void goToFragment(int token, const QString &fragment);
    void goToLegacyAnchor(int token, const QVariantMap &params);
    void goToBbifAnchor(int token, const QVariantMap &params);
    void goToOffset(int token, int offset);
    /** `inputTag` (0 for none) comes back in the frame's meta so the viewport can match the frame to its input. */
    void move(int token, int dir, int inputTag = 0);
    void scrollBy(int token, int deltaY, int inputTag = 0);
    /**
     * Sends the page on screen again with its pixels, even though the engine believes the surface
     * shows it (the viewport could not show or keep the last frame). Never repaints a stale session.
     */
    void repaint(int token);
    void setStyle(int token, const QVariantMap &params);
    void setFont(int token, const QString &fontId, const QString &customFilePath);
    void setViewportSize(int token, int width, int height);
    void relayout(int token);
    /**
     * Lays out and paints a fixed sample text with a draft style into a bounded frame
     * (nativereaderpreview.cpp) and emits stylePreviewRendered(). Independent of the book on
     * screen: it never reads or writes the window state (m_layoutBlocks, m_pages,
     * m_lastShownKey, the preload frames), the layout disk cache, the live glyph cache or the
     * session; it uses a private glyph atlas that is freed when the job ends. Dropped when
     * `serial` is no longer the latest (setLatestPreviewSerial) or a visible job waits.
     * @param params fontId, fontFile (file URL of a custom font, may be empty), fontSize,
     *               lineHeightPct, marginPx, align, paper, paperCustom, paragraphSpacing,
     *               firstLineIndent, width, height
     */
    void renderStylePreview(int serial, const QVariantMap &params);
    /**
     * Speculative work for the page on screen (nativereaderpreload.cpp): `kind` is a
     * core::PreloadKind. Does nothing when the session is stale, a visible job waits, or the
     * budget has no room; never changes what is on screen.
     */
    void preload(int token, int kind);
    void shutdown();
    /**
     * Gives memory back for a device low-memory warning (nativereadercache.cpp): drops L2 windows,
     * glyphs and images in core::shrinkOrder() down to core::shrinkTargetBytes() for `pressure`
     * (1 = low, 2 = critical; anything else is treated as normal and changes nothing). The active
     * window and the page on screen stay. Emits memoryTrimmed().
     */
    void onLowMemory(int pressure);
    /** Deletes every book's layout cache folder (nativereadercache.cpp); emits layoutCacheCleared(). */
    void clearLayoutCache();

Q_SIGNALS:
    void frameRendered(int token, const QByteArray &rgbaPixels, const QVariantMap &meta);
    void openFailed(int token, const QString &reason);
    /** After onLowMemory(): the pressure handled and how many cache bytes were released. */
    void memoryTrimmed(int pressure, qulonglong freedBytes);
    /** After clearLayoutCache(): whether every folder was removed and how many books it covered. */
    void layoutCacheCleared(bool ok, int books);
    /** A style preview frame: premultiplied RGBA, at most kPreviewMaxBytes; only for the latest serial. */
    void stylePreviewRendered(int serial, const QByteArray &rgbaPixels, int width, int height);
    /**
     * A preview of the latest serial was dropped only because reader work waited (nothing was
     * drawn, no failure): the viewport may submit it once more behind that work.
     */
    void stylePreviewSkipped(int serial);

private:
    struct GlyphCacheKey {
        GlyphCacheKey() : fontIndex(0), glyphId(0), pixelSize(0), bold(false), italic(false) {}

        int fontIndex;
        unsigned long glyphId;
        int pixelSize;
        bool bold;
        bool italic;
        std::string fontId;

        bool operator<(const GlyphCacheKey &other) const;
    };

    /** Glyph bitmaps of one style preview: private, bounded, gone with the job. */
    struct PreviewAtlas;

    /** A scaled illustration is cached per requested size, so a resize decodes again. */
    struct ImageCacheKey {
        ImageCacheKey() : resourceId(0), width(0), height(0) {}
        ImageCacheKey(unsigned long id, int w, int h) : resourceId(id), width(w), height(h) {}

        unsigned long resourceId;
        int width;
        int height;

        bool operator<(const ImageCacheKey &other) const;
    };

    /** An L2 entry: everything needed to show a chunk window again without reading or shaping. */
    struct WindowState {
        WindowState() : firstChunk(0), lastChunk(0), centerChunk(0) {}

        /** Found by ADL in BoundedLru::insertSwap: moves the vectors instead of copying them. */
        friend void swap(WindowState &a, WindowState &b)
        {
            a.rawBlocks.swap(b.rawBlocks);
            a.rawChunkIds.swap(b.rawChunkIds);
            a.rawCumCodepoints.swap(b.rawCumCodepoints);
            a.layoutBlocks.swap(b.layoutBlocks);
            a.layoutKey.swap(b.layoutKey);
            std::swap(a.firstChunk, b.firstChunk);
            std::swap(a.lastChunk, b.lastChunk);
            std::swap(a.centerChunk, b.centerChunk);
        }

        std::vector<berryreader::core::BbifBlockData> rawBlocks;
        std::vector<unsigned long> rawChunkIds;
        std::vector<unsigned long> rawCumCodepoints;
        std::vector<berryreader::core::LayoutBlock> layoutBlocks;
        std::string layoutKey;
        unsigned long firstChunk;
        unsigned long lastChunk;
        unsigned long centerChunk;
    };

    typedef berryreader::core::BoundedLru<std::string, WindowState> WindowCache;
    typedef berryreader::core::BoundedLru<GlyphCacheKey, HarfBuzzShaper::RasterizedGlyph> GlyphCache;
    typedef berryreader::core::BoundedLru<ImageCacheKey, QImage> ImageCache;

    /** A frame rendered ahead of time for one page of the active layout (nativereaderpreload.cpp). */
    struct PreFrame {
        PreFrame() : page(-1), epoch(0), bytes(0) {}

        int page;
        unsigned long epoch;
        QByteArray pixels;
        unsigned long long bytes;
    };

    // Style preview (nativereaderpreview.cpp).
    bool previewObsolete(int serial) const;
    /** Emits stylePreviewSkipped() when `serial` is still the latest and visible work waits. */
    void notePreviewYielded(int serial);
    struct PreviewCancel;
    static bool previewCancelThunk(void *context);
    const HarfBuzzShaper::RasterizedGlyph *previewGlyph(const std::string &fontId, int fontIndex,
                                                        int pixelSize, bool bold, bool italic,
                                                        unsigned long glyphId);

    // Preloading and render-on-demand (nativereaderpreload.cpp).
    bool shouldYield() const;
    static bool yieldThunk(void *context);
    void invalidatePreloads();
    void trimPreFrames(int keepFirst, int keepLast);
    bool takePreFrame(int page, QByteArray *pixels);
    void planPreloads(int token);
    void preloadFrame(int dir);
    bool preloadWindow(int spineIndex, const berryreader::core::WindowTarget &target);
    std::string frameKey() const;

    // Window reading and layout shared by the active and the preload path (nativereaderwindow.cpp).
    bool readWindowBlocks(const berryreader::core::BbifReader *reader, unsigned long chIdx,
                          unsigned long firstBlock, unsigned long blockCount,
                          const berryreader::core::BbifIndexRecord &centerRec, bool speculative,
                          WindowState *out);
    /** Cancel check of the index reads of a window: stale session, or a visible job waits. */
    struct WindowReadCancel;
    static bool windowReadCancelThunk(void *context);
    bool layoutWindowBlocks(const berryreader::core::BbifReader *reader,
                            const std::vector<berryreader::core::BbifBlockData> &raw,
                            const std::vector<unsigned long> &chunkIds,
                            const std::vector<unsigned long> &cumCodepoints,
                            const berryreader::core::LayoutConfig &config, bool speculative,
                            std::vector<berryreader::core::LayoutBlock> *out);
    static unsigned long long windowBytes(const WindowState &state);

    // Session lifecycle (nativereadercache.cpp).
    bool beginJob(int token);
    bool isStale() const;
    std::string windowId(int spineIndex, unsigned long centerChunk) const;
    void retireActiveWindow();
    bool restoreWindow(const std::string &id, const std::string &layoutKey);
    void reserveActiveBytes();
    void releaseActiveBytes();
    void dropWindowState();
    bool loadLayoutFromDisk(const std::string &layoutKey);
    bool loadLayoutFromDiskFor(unsigned long centerChunk,
                               const std::vector<berryreader::core::BbifBlockData> &raw,
                               const std::string &layoutKey,
                               std::vector<berryreader::core::LayoutBlock> *out);
    void storeLayoutToDisk(const std::string &layoutKey);
    bool abortWindowLoad(const std::string &previousId, const std::string &previousKey);

    bool ensureSampleLoaded();
    /** Loads the window for `target` (what to open: chapter start, block, offset, end, ...). */
    bool loadChapterWindow(int spineIndex, const berryreader::core::WindowTarget &target,
                           const QString &fragment);
    /**
     * Opens `requested`, or the nearest chapter that has blocks in direction `dir` (+1 or -1);
     * with `bothWays` the other direction is tried when that finds none. A skipped chapter opens at
     * its start going forward and at its end going backward (the saved block of an empty chapter
     * means nothing). On failure `m_openFail` tells why; no window is touched when it is
     * kOpenFailNoReadableChapter.
     * @param loaded receives the chapter that was opened (may be null)
     */
    bool loadReadableChapter(int requested, int dir, bool bothWays,
                             const berryreader::core::WindowTarget &target,
                             const QString &fragment, int *loaded);
    bool rebuildLayoutAndLocate(const berryreader::core::ResolvedTarget &target,
                                bool forceRelayout);
    void initScrollWindow(const berryreader::core::ResolvedTarget &target);
    void slideScrollWindowForDelta(int deltaY);
    void scrollScrollWindow(int deltaY, QString *outEdge);
    bool stepChunkOrChapter(int dir);
    void paintAndEmit(int token, const QString &edge, bool isOpenReady);
#ifdef BR_DEVTOOLS
    /** Adds the diagnostic figures of one frame to its meta map (nativereaderdiag.cpp). */
    void addDiagMeta(QVariantMap *meta, qint64 renderMs);
#endif
    void registerCustomFontFromUrl(const QString &fontId, const QString &fileUrl);
    const HarfBuzzShaper::RasterizedGlyph *cachedGlyph(const std::string &fontId, int fontIndex,
                                                       int pixelSize, bool bold, bool italic,
                                                       unsigned long glyphId);
    /** The cached image, or `*refused` when the budget would not keep it (0: not drawable). */
    const QImage *cachedScaledImage(unsigned long resourceId, int targetW, int targetH,
                                    QImage *refused);
    const berryreader::core::BbifReader *activeReader() const;
    unsigned long activeChapterCodepoints(int spineIndex) const;
    std::string activeChapterHash(int spineIndex) const;
    std::string activeChapterHref(int spineIndex) const;
    const std::vector<berryreader::core::BbifTocEntry> &activeToc() const;

    const SessionToken *m_session;
    NativeWorkerPool *m_pool;   ///< Feeds preloads, signals visible work (not owned, may be null).
    mutable QAtomicInt m_previewSerial;  ///< Newest style-preview request (written from the UI thread).
    PreviewAtlas *m_previewAtlas;    ///< Set only while a preview paints; cachedGlyph() then uses it.
    int m_activeToken;   ///< Ticket of the command being executed (cancellation checkpoints).
    StoragePaths m_paths;
    HarfBuzzShaper m_shaper;
    IcuBidiAnalyzer m_bidi;
    IcuLineBreakAnalyzer m_lineBreaker;
    BbifStore m_store;
    LayoutDiskCache m_layoutDisk;

    // Cache tiers. m_budget must be declared before the caches that charge it.
    berryreader::core::CacheBudget m_budget;
    WindowCache m_windowCache;
    GlyphCache m_glyphCache;
    ImageCache m_imageCache;
    HarfBuzzShaper::RasterizedGlyph m_glyphFallback;  ///< One glyph the budget refused to keep.
    std::string m_activeWindowId;   ///< Id of the window in m_rawBlocks/m_layoutBlocks ("" for none).
    std::string m_pendingStoreKey;  ///< Layout key to write to L3 after the next frame ("" for none).
    unsigned long m_windowCenterChunk;
    unsigned long long m_activeLayoutBytes;   ///< Charged to kCacheLayout for the active window.
    unsigned long long m_activeContentBytes;  ///< Charged to kCacheContent for the active raw blocks.
    unsigned long m_windowHits;
    unsigned long m_diskHits;
    unsigned long m_diskRebuilds;

    // Preloading and render on demand.
    std::vector<PreFrame> m_preFrames;   ///< Charged to kCacheBuffers.
    unsigned long long m_preFrameBytes;
    unsigned long m_frameEpoch;          ///< Bumped by anything that changes how a page looks.
    std::string m_lastShownKey;          ///< frameKey() of the frame last sent ("" for none).
    int m_lastDir;                       ///< Direction of the last move: -1 or 1.
    unsigned long m_framesPainted;
    unsigned long m_framesUnchanged;
    int m_frameInputTag;                 ///< Input tag of the command being answered, 0 for none.
    unsigned long m_preloadFramesUsed;
    unsigned long m_preloadsDone;
    unsigned long m_preloadsAborted;
    unsigned long m_preloadedWindows;
    /** Wall time of the last window layout done for a visible page, -1 once reported (diagnostics). */
    qint64 m_lastLayoutMs;

    bool m_sampleReady;
    std::vector<unsigned char> m_sampleContentBytes;
    std::vector<unsigned char> m_sampleIndexBytes;
    std::vector<unsigned char> m_sampleStylesBytes;
    berryreader::core::BbifMemorySource *m_sampleContentSrc;
    berryreader::core::BbifMemorySource *m_sampleIndexSrc;
    berryreader::core::BbifReader m_sampleReader;
    berryreader::core::BbifManifest m_sampleManifest;
    std::vector<berryreader::core::BbifTocEntry> m_sampleToc;

    bool m_isBook;
    QString m_bookId;
    QString m_generation;
    QStringList m_chapterHrefs;
    int m_chapterIndex;
    unsigned long m_chapterFirstBlock;
    unsigned long m_chapterBlockCount;
    unsigned long m_windowFirstChunk;
    unsigned long m_windowLastChunk;

    berryreader::core::ReaderStyle m_style;
    std::string m_fontId;
    int m_viewportWidth;
    int m_viewportHeight;
    std::string m_lastLayoutKey;
    bool m_hasContent;
    /** Why the last loadChapterWindow / loadReadableChapter failed (core::OpenFailKind). */
    berryreader::core::OpenFailKind m_openFail;

    std::vector<berryreader::core::BbifBlockData> m_rawBlocks;
    std::vector<unsigned long> m_rawChunkIds;
    std::vector<unsigned long> m_rawCumCodepoints;
    std::vector<berryreader::core::LayoutBlock> m_layoutBlocks;
    std::vector<berryreader::core::PageSlice> m_pages;
    int m_currentPage;
    berryreader::core::ScrollWindow m_scrollWindow;
    std::size_t m_scrollStartIdx;
    std::size_t m_scrollEndIdx;
};

#endif

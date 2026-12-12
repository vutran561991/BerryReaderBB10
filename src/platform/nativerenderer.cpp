// Frame rasterization helper for NativeReaderEngine (split from nativereaderengine.cpp to
// keep each file under ~350 lines). Renders LayoutLines onto a premultiplied RGBA buffer.
#include "nativereaderengine.h"

#ifdef BR_DEVTOOLS
#include <QtCore/QElapsedTimer>
#endif
#include <QtCore/QSize>
#include <QtGui/QImage>
#include <QtGui/QImageReader>

#include "core/pixelcanvas.h"
#include "imagedecoder.h"
#include "linkmeta.h"
#include "sessiontoken.h"

namespace core = berryreader::core;

namespace {

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

std::string snippetFor(const std::vector<core::BbifBlockData> &blocks, unsigned long blockId,
                       unsigned long codepointOffset)
{
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].blockId == blockId) {
            const std::size_t byteOff = core::byteOffsetForCodepoint(
                blocks[i].text, static_cast<std::size_t>(codepointOffset));
            if (byteOff >= blocks[i].text.size()) {
                return std::string();
            }
            const std::string sub = blocks[i].text.substr(byteOff, core::kAnchorSnippetMax);
            const std::size_t safeEnd = core::clampToClusterBoundary(sub, sub.size());
            return sub.substr(0, safeEnd);
        }
    }
    return std::string();
}

void blendPremultipliedRgbaImage(core::PixelCanvas *canvas, int dstX, int dstY, const QImage &img)
{
    if (!canvas || !canvas->isValid() || img.isNull()) {
        return;
    }
    const QImage conv = img.format() == QImage::Format_ARGB32_Premultiplied
        ? img
        : img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = conv.width();
    const int h = conv.height();
    for (int row = 0; row < h; ++row) {
        const QRgb *scan = reinterpret_cast<const QRgb *>(conv.constScanLine(row));
        for (int col = 0; col < w; ++col) {
            const QRgb px = scan[col];
            const unsigned char a = static_cast<unsigned char>(qAlpha(px));
            if (a == 0) {
                continue;
            }
            // QImage ARGB32_Premultiplied already stores premultiplied RGB components.
            const unsigned char r = static_cast<unsigned char>(qRed(px));
            const unsigned char g = static_cast<unsigned char>(qGreen(px));
            const unsigned char b = static_cast<unsigned char>(qBlue(px));
            const unsigned char mask = 255;
            if (a == 255) {
                canvas->blendMask(dstX + col, dstY + row, &mask, 1, 1, 1,
                                  core::RenderColor(r, g, b, 255));
            } else {
                // Recover approximate straight RGB so PixelCanvas::blendMask blends cleanly.
                const unsigned char sr = static_cast<unsigned char>((static_cast<unsigned int>(r) * 255U) / a);
                const unsigned char sg = static_cast<unsigned char>((static_cast<unsigned int>(g) * 255U) / a);
                const unsigned char sb = static_cast<unsigned char>((static_cast<unsigned int>(b) * 255U) / a);
                canvas->blendMask(dstX + col, dstY + row, &a, 1, 1, 1,
                                  core::RenderColor(sr, sg, sb, 255));
            }
        }
    }
}

} // namespace

bool NativeReaderEngine::GlyphCacheKey::operator<(const GlyphCacheKey &other) const
{
    if (fontIndex != other.fontIndex) return fontIndex < other.fontIndex;
    if (glyphId != other.glyphId) return glyphId < other.glyphId;
    if (pixelSize != other.pixelSize) return pixelSize < other.pixelSize;
    if (bold != other.bold) return bold < other.bold;
    if (italic != other.italic) return italic < other.italic;
    return fontId < other.fontId;
}

const HarfBuzzShaper::RasterizedGlyph *NativeReaderEngine::cachedGlyph(
    const std::string &fontId, int fontIndex, int pixelSize, bool bold, bool italic,
    unsigned long glyphId)
{
    if (m_previewAtlas) {
        // A style preview is painting: it has its own small atlas and never touches the live cache.
        return previewGlyph(fontId, fontIndex, pixelSize, bold, italic, glyphId);
    }
    GlyphCacheKey key;
    key.fontIndex = fontIndex;
    key.glyphId = glyphId;
    key.pixelSize = pixelSize;
    key.bold = bold;
    key.italic = italic;
    key.fontId = fontId;
    const HarfBuzzShaper::RasterizedGlyph *hit = m_glyphCache.find(key);
    if (hit) {
        return hit;
    }
    HarfBuzzShaper::RasterizedGlyph glyph;
    if (!m_shaper.rasterizeGlyph(fontId, fontIndex, pixelSize, bold, italic, glyphId, &glyph)) {
        return 0;
    }
    // The 8 MiB glyph budget (and the entry cap) evicts the least recently used bitmaps; a
    // bitmap the budget refuses is still drawn once through the one-slot fallback below.
    const unsigned long long bytes = glyph.mask.size() + sizeof(HarfBuzzShaper::RasterizedGlyph) +
                                     sizeof(GlyphCacheKey);
    const HarfBuzzShaper::RasterizedGlyph *stored = m_glyphCache.insert(key, glyph, bytes);
    if (stored) {
        return stored;
    }
    m_glyphFallback = glyph;
    return &m_glyphFallback;
}

const QImage *NativeReaderEngine::cachedScaledImage(unsigned long resourceId,
                                                    int targetW, int targetH, QImage *refused)
{
    if (!m_isBook || !m_store.isOpen() || targetW <= 0 || targetH <= 0) {
        return 0;
    }
    const ImageCacheKey key(resourceId, targetW, targetH);
    const QImage *hit = m_imageCache.find(key);
    if (hit) {
        return hit;
    }
    const QString path = m_store.resourceFilePath(resourceId);
    QImage img;
    // Bounded decode straight to the target size; refused or cancelled images get a placeholder.
    if (path.isEmpty() ||
        !ImageDecoder::decodeScaled(path, targetW, targetH, kMaxSingleImageBytes, m_session,
                                    m_activeToken, &img)) {
        return 0;
    }
    const unsigned long long bytes = static_cast<unsigned long long>(img.byteCount());
    const QImage *stored = m_imageCache.insert(key, img, bytes);
    if (stored) {
        return stored;
    }
    // Drawn once and gone with the caller: nothing outside the budget outlives the paint.
    *refused = img;
    return refused;
}

void NativeReaderEngine::renderFrame(const std::vector<core::LayoutBlock> &blocks,
                                     const std::vector<core::PageLineSlice> &lines,
                                     const core::LayoutConfig &config,
                                     const core::ThemeColors &colors,
                                     QByteArray *outPixels)
{
    const int w = config.viewportWidth;
    const int h = config.viewportHeight;
    const int stride = w * 4;
    outPixels->resize(stride * h);
    core::PixelCanvas canvas(reinterpret_cast<unsigned char *>(outPixels->data()), w, h, stride);
    canvas.clear(colors.background);

    const int contentLeft = config.marginPx;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const core::PageLineSlice &slice = lines[i];
        if (slice.blockIdx >= blocks.size()) {
            continue;
        }
        const core::LayoutBlock &blk = blocks[slice.blockIdx];
        if (slice.lineIdx >= blk.lines.size()) {
            continue;
        }
        const core::LayoutLine &line = blk.lines[slice.lineIdx];
        const int drawX = contentLeft + line.xOffsetPx;
        const int drawY = slice.drawY;

        if (line.isRule) {
            canvas.fillRect(drawX, drawY + line.heightPx / 2, line.widthPx, 2, colors.rule);
            continue;
        }
        if (line.isImage && line.resourceId != core::kBbifNoResource) {
            QImage refused;
            const QImage *img = cachedScaledImage(line.resourceId, line.imageWidthPx,
                                                  line.imageHeightPx, &refused);
            if (img) {
                blendPremultipliedRgbaImage(&canvas, drawX, drawY, *img);
            } else {
                canvas.fillRect(drawX, drawY, line.imageWidthPx, line.imageHeightPx, colors.rule);
            }
            continue;
        }
        if (line.isDegradedNotice) {
            canvas.fillRect(contentLeft, drawY + 2, 3,
                            line.heightPx > 4 ? line.heightPx - 4 : line.heightPx, colors.muted);
        }
        if (line.hasBullet && line.bulletIndentPx >= 8) {
            const int dotSize = config.fontSize / 4 > 3 ? config.fontSize / 4 : 3;
            const int dotX = contentLeft + line.bulletIndentPx - dotSize * 2;
            const int dotY = drawY + line.baselinePx - dotSize - 1;
            canvas.fillRect(dotX, dotY, dotSize, dotSize, colors.foreground);
        }

        const int baselineY = drawY + line.baselinePx;
        for (std::size_t r = 0; r < line.runs.size(); ++r) {
            const core::LayoutRun &run = line.runs[r];
            const core::RenderColor ink = run.isLink ? colors.accent
                : (line.isDegradedNotice ? colors.muted : colors.foreground);
            long penFixed = static_cast<long>(drawX + run.xPx) * 64L;
            for (std::size_t g = 0; g < run.glyphs.size(); ++g) {
                const core::ShapedGlyph &sg = run.glyphs[g];
                const HarfBuzzShaper::RasterizedGlyph *bm = cachedGlyph(
                    config.fontId, run.fontIndex, run.pixelSize, run.bold, run.italic, sg.glyphId);
                if (bm && !bm->mask.empty() && bm->width > 0 && bm->height > 0) {
                    const int gx = static_cast<int>((penFixed + sg.xOffset + 32L) / 64L) + bm->left;
                    const int gy = baselineY - static_cast<int>((sg.yOffset + 32L) / 64L) - bm->top;
                    canvas.blendMask(gx, gy, &bm->mask[0], bm->width, bm->height, bm->width, ink);
                }
                penFixed += sg.xAdvance;
            }
            if (run.underline && run.widthPx > 0) {
                canvas.fillRect(drawX + run.xPx, baselineY + 2, run.widthPx, 1, ink);
            }
            if (run.strike && run.widthPx > 0) {
                canvas.fillRect(drawX + run.xPx, baselineY - line.fontPixelSize / 3,
                                run.widthPx, 1, ink);
            }
        }
    }
}

void NativeReaderEngine::paintAndEmit(int token, const QString &edge, bool isOpenReady)
{
    // The tag answers one frame only, whatever happens to it.
    const int inputTag = m_frameInputTag;
    m_frameInputTag = 0;
    if (!m_hasContent) return;
    // A command of a closed or switched book never paints or emits (D.3 cancellation).
    if (m_session && !m_session->isCurrent(token)) return;
    m_activeToken = token;
    const core::LayoutConfig cfg = core::makeLayoutConfig(
        m_fontId, m_style, m_viewportWidth, m_viewportHeight);
    const core::ThemeColors colors = core::themeColorsFor(m_style.paper, m_style.paperCustom);
    std::vector<core::PageLineSlice> visible;
    unsigned long blk = m_chapterFirstBlock;
    unsigned long cp = 0;
    unsigned long cumCp = 0;
    int pageNo = 1;
    int pageCount = 1;
    int permille = 0;

    if (m_style.paged) {
        pageCount = m_pages.empty() ? 1 : static_cast<int>(m_pages.size());
        if (m_currentPage < 0) m_currentPage = 0;
        if (m_currentPage >= pageCount) m_currentPage = pageCount - 1;
        pageNo = m_currentPage + 1;
        if (!m_pages.empty()) {
            visible = m_pages[m_currentPage].lines;
            blk = m_pages[m_currentPage].startBlockId;
            cp = m_pages[m_currentPage].startCodepoint;
            const bool atEnd = (m_currentPage + 1 == pageCount) &&
                (!m_rawBlocks.empty() && m_rawBlocks.back().blockId + 1 >=
                 m_chapterFirstBlock + m_chapterBlockCount);
            permille = core::Paginator::chapterProgressPermille(
                m_layoutBlocks, m_pages[m_currentPage],
                activeChapterCodepoints(m_chapterIndex), atEnd);
        }
    } else {
        m_scrollWindow.visibleLines(&visible);
        m_scrollWindow.currentLocation(&blk, &cp, &cumCp);
        const int vh = cfg.viewportHeight > 0 ? cfg.viewportHeight : 1;
        pageCount = (m_scrollWindow.totalHeightPx() + vh - 1) / vh;
        if (pageCount < 1) pageCount = 1;
        pageNo = (m_scrollWindow.scrollY() / vh) + 1;
        if (pageNo > pageCount) pageNo = pageCount;
        const unsigned long totalCp = activeChapterCodepoints(m_chapterIndex);
        const bool atEnd = (m_scrollWindow.scrollY() >= m_scrollWindow.maxScrollY()) &&
            (m_scrollEndIdx >= m_layoutBlocks.size()) &&
            (!m_rawBlocks.empty() && m_rawBlocks.back().blockId + 1 >=
             m_chapterFirstBlock + m_chapterBlockCount);
        permille = atEnd ? 1000 : core::anchorProgressPermille(
            static_cast<int>(cumCp + cp), static_cast<int>(totalCp));
    }

    for (std::size_t i = 0; i < m_layoutBlocks.size(); ++i) {
        if (m_layoutBlocks[i].blockId == blk) {
            cumCp = m_layoutBlocks[i].cumCodepoints;
            break;
        }
    }
    const int legacyOffset = static_cast<int>(cumCp + cp);
    // The slices of a scroll frame index the scroll window's own block list (the window starts at
    // chapter block k > 0), the slices of a paged frame index the chapter list: draw and hit-test
    // against the list the slices were computed from.
    const std::vector<core::LayoutBlock> &drawBlocks =
        m_style.paged ? m_layoutBlocks : m_scrollWindow.blocks();
    // Render on demand: a frame equal to the one on screen (a move that hit a book edge, a
    // repeated command) is not painted or sent, and a page whose frame a preload already painted
    // is shown without painting again. Opening a page always sends its frame.
    const std::string shownKey = frameKey();
    const bool damaged = isOpenReady || m_lastShownKey.empty() || shownKey != m_lastShownKey;
    QByteArray pixels;
#ifdef BR_DEVTOOLS
    qint64 renderMs = -1;  // stays -1 when nothing was painted here
#endif
    if (!damaged) {
        ++m_framesUnchanged;
    } else if (m_style.paged && takePreFrame(m_currentPage, &pixels)) {
        ++m_preloadFramesUsed;
        ++m_framesPainted;
    } else {
#ifdef BR_DEVTOOLS
        QElapsedTimer renderClock;
        renderClock.start();
#endif
        renderFrame(drawBlocks, visible, cfg, colors, &pixels);
#ifdef BR_DEVTOOLS
        renderMs = renderClock.elapsed();
#endif
        ++m_framesPainted;
    }
    if (m_session && !m_session->isCurrent(token)) return;
    if (damaged) {
        m_lastShownKey = shownKey;
    }
    const std::string snip = snippetFor(m_rawBlocks, blk, cp);
    const std::string hash = activeChapterHash(m_chapterIndex);

    QVariantMap meta;
    meta.insert("width", cfg.viewportWidth);
    meta.insert("height", cfg.viewportHeight);
    meta.insert("chapterHref", fromUtf8(activeChapterHref(m_chapterIndex)));
    meta.insert("spineIndex", m_chapterIndex);
    meta.insert("blockId", static_cast<qulonglong>(blk));
    meta.insert("codepointOffset", static_cast<qulonglong>(cp));
    meta.insert("legacyOffset", legacyOffset);
    meta.insert("snippet", fromUtf8(snip));
    meta.insert("contentHash", fromUtf8(hash));
    meta.insert("generation", m_generation);
    meta.insert("isBook", m_isBook);
    meta.insert("page", pageNo);
    meta.insert("pages", pageCount);
    meta.insert("permille", permille);
    meta.insert("paged", m_style.paged);
    meta.insert("edge", edge);
    meta.insert("isOpenReady", isOpenReady);
    meta.insert("damaged", damaged);
    meta.insert("inputTag", inputTag);
    if (m_isBook) {
        // Where the links of this page are: the viewport matches a tap against the page it shows.
        std::vector<core::LinkBox> links;
        core::collectLinkBoxes(drawBlocks, m_rawBlocks, visible, cfg.marginPx, &links);
        meta.insert("links", linkBoxesToMeta(links));
    }
#ifdef BR_DEVTOOLS
    addDiagMeta(&meta, renderMs);
#endif

    emit frameRendered(token, pixels, meta);

    // L3 write goes after the frame is out, so the first page of a window is never delayed.
    if (!m_pendingStoreKey.empty()) {
        const std::string key = m_pendingStoreKey;
        m_pendingStoreKey.clear();
        storeLayoutToDisk(key);
    }
    // Speculative work for the neighbours of the page just shown (queued behind visible work).
    planPreloads(token);
}

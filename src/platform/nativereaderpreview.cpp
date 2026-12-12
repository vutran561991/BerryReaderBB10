// Bounded style preview of NativeReaderEngine: lays out a
// fixed sample text with a draft style and paints it into a small frame for the Typography and
// Paper Sheets. It is a separate path: it never reads or writes the window state of the book on
// screen (m_layoutBlocks, m_pages, m_lastShownKey, the preload frames), the layout disk cache or
// the live glyph cache, so the reading viewport and its position cannot change.
#include "nativereaderengine.h"

#include <QtCore/QUrl>

#include "core/fontcatalog.h"
#include "core/textlayout.h"
#include "nativeworkerpool.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/**
 * The sample: a heading and three body paragraphs (two Vietnamese, one English), bundled in the
 * program so the preview needs no book. Several paragraphs make the paragraph spacing and the
 * first-line indent visible.
 */
const char *const kSampleTexts[] = {
    "Xem tr\xC6\xB0\xE1\xBB\x9B" "c",
    "Quiet pages. Clear thoughts.",
    "Bu\xE1\xBB\x95i s\xC3\xA1ng y\xC3\xAAn t\xC4\xA9nh b\xC3\xAAn b\xE1\xBB\x9D bi\xE1\xBB\x83n.",
    "\xC4\x90o\xE1\xBA\xA1n v\xC4\x83n th\xE1\xBB\xA9 ba cho th\xE1\xBA\xA5y kho\xE1\xBA\xA3ng c\xC3\xA1" "ch gi\xE1\xBB\xAF" "a c\xC3\xA1" "c "
    "\xC4\x91o\xE1\xBA\xA1n v\xC3\xA0 th\xE1\xBB\xA5t l\xE1\xBB\x81 d\xC3\xB2ng \xC4\x91\xE1\xBA\xA7u."
};
const int kSampleCount = static_cast<int>(sizeof(kSampleTexts) / sizeof(kSampleTexts[0]));

/** Code points of valid UTF-8 text (continuation bytes are not counted). */
unsigned long countCodepoints(const std::string &text)
{
    unsigned long count = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

std::vector<core::BbifBlockData> sampleBlocks()
{
    std::vector<core::BbifBlockData> blocks;
    for (int i = 0; i < kSampleCount; ++i) {
        core::BbifBlockData block;
        block.blockId = static_cast<unsigned long>(i);
        block.type = (i == 0) ? core::kBbifBlockHeading1 : core::kBbifBlockParagraph;
        block.text = kSampleTexts[i];
        block.codepointCount = countCodepoints(block.text);
        blocks.push_back(block);
    }
    return blocks;
}

/** Keeps the frame inside [min, max] on each side and inside kPreviewMaxBytes. */
void boundPreviewSize(int *width, int *height)
{
    // Copies of the class constants: no reference to a member that has no out-of-class definition.
    const int minSide = NativeReaderEngine::kPreviewMinSide;
    const int maxSide = NativeReaderEngine::kPreviewMaxSide;
    const int maxBytes = NativeReaderEngine::kPreviewMaxBytes;
    int w = *width;
    int h = *height;
    w = w < minSide ? minSide : (w > maxSide ? maxSide : w);
    h = h < minSide ? minSide : (h > maxSide ? maxSide : h);
    const int maxH = maxBytes / (w * 4);
    if (h > maxH) {
        h = maxH < minSide ? minSide : maxH;
    }
    *width = w;
    *height = h;
}

} // namespace

/** Glyph bitmaps of one preview: bounded by bytes, freed when the job ends. */
struct NativeReaderEngine::PreviewAtlas {
    PreviewAtlas() : bytes(0) {}

    std::map<GlyphCacheKey, HarfBuzzShaper::RasterizedGlyph> glyphs;
    unsigned long long bytes;
    HarfBuzzShaper::RasterizedGlyph spill;  ///< One bitmap the byte cap refused to keep.
};

/** Context of the cancel check that the sample layout polls between blocks. */
struct NativeReaderEngine::PreviewCancel {
    const NativeReaderEngine *engine;
    int serial;
};

bool NativeReaderEngine::previewObsolete(int serial) const
{
    // Replaced or cancelled (another serial), or the reader has visible work to do: a preview is
    // never worth making the page wait.
    return m_previewSerial.fetchAndAddOrdered(0) != serial ||
           (m_pool != 0 && m_pool->visiblePending());
}

void NativeReaderEngine::notePreviewYielded(int serial)
{
    // A newer or cancelled request is simply gone; a genuine failure (nothing to draw) is not a
    // yield either, so only "latest and the reader has work" asks for one more try.
    if (m_previewSerial.fetchAndAddOrdered(0) == serial && m_pool != 0 && m_pool->visiblePending()) {
        emit stylePreviewSkipped(serial);
    }
}

bool NativeReaderEngine::previewCancelThunk(void *context)
{
    const PreviewCancel *c = static_cast<const PreviewCancel *>(context);
    return c->engine->previewObsolete(c->serial);
}

const HarfBuzzShaper::RasterizedGlyph *NativeReaderEngine::previewGlyph(
    const std::string &fontId, int fontIndex, int pixelSize, bool bold, bool italic,
    unsigned long glyphId)
{
    GlyphCacheKey key;
    key.fontIndex = fontIndex;
    key.glyphId = glyphId;
    key.pixelSize = pixelSize;
    key.bold = bold;
    key.italic = italic;
    key.fontId = fontId;
    std::map<GlyphCacheKey, HarfBuzzShaper::RasterizedGlyph>::const_iterator hit =
        m_previewAtlas->glyphs.find(key);
    if (hit != m_previewAtlas->glyphs.end()) {
        return &hit->second;
    }
    HarfBuzzShaper::RasterizedGlyph glyph;
    if (!m_shaper.rasterizeGlyph(fontId, fontIndex, pixelSize, bold, italic, glyphId, &glyph)) {
        return 0;
    }
    const unsigned long long bytes = glyph.mask.size() + sizeof(HarfBuzzShaper::RasterizedGlyph) +
                                     sizeof(GlyphCacheKey);
    if (m_previewAtlas->bytes + bytes > kPreviewMaxGlyphBytes) {
        // Over the preview's own cap: drawn once through the spill slot, not kept.
        m_previewAtlas->spill = glyph;
        return &m_previewAtlas->spill;
    }
    m_previewAtlas->bytes += bytes;
    return &m_previewAtlas->glyphs.insert(std::make_pair(key, glyph)).first->second;
}

void NativeReaderEngine::renderStylePreview(int serial, const QVariantMap &params)
{
    if (previewObsolete(serial)) {
        notePreviewYielded(serial);
        return;
    }
    std::string fontId = utf8(params.value("fontId").toString());
    if (!core::isKnownFontId(fontId)) {
        fontId = core::kDefaultFontId;
    }
    // A custom font is registered under its id as setFont() does (the shaper only maps the id to
    // the file); a built-in font needs nothing.
    registerCustomFontFromUrl(QString::fromUtf8(fontId.c_str()), params.value("fontFile").toString());

    core::ReaderStyle style;
    style.fontSize = params.value("fontSize").toInt();
    style.lineHeightPct = params.value("lineHeightPct").toInt();
    style.marginPx = params.value("marginPx").toInt();
    style.align = utf8(params.value("align").toString());
    style.paper = utf8(params.value("paper").toString());
    style.paperCustom = utf8(params.value("paperCustom").toString());
    style.paragraphSpacing = utf8(params.value("paragraphSpacing").toString());
    style.firstLineIndent = utf8(params.value("firstLineIndent").toString());
    style.paged = true;
    style = core::clampReaderStyle(style);
    style.paged = true;
    int width = params.value("width").toInt();
    int height = params.value("height").toInt();
    boundPreviewSize(&width, &height);

    const core::LayoutConfig cfg = core::makeLayoutConfig(fontId, style, width, height);
    const core::ThemeColors colors = core::themeColorsFor(style.paper, style.paperCustom);

    const std::vector<core::BbifBlockData> blocks = sampleBlocks();
    const std::vector<unsigned long> chunkIds(blocks.size(), 0UL);
    std::vector<unsigned long> cumulative;
    unsigned long total = 0;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        cumulative.push_back(total);
        total += blocks[i].codepointCount;
    }
    PreviewCancel cancel;
    cancel.engine = this;
    cancel.serial = serial;
    core::TextLayout layout(&m_bidi, &m_lineBreaker, &m_shaper);
    layout.setCancelCheck(&NativeReaderEngine::previewCancelThunk, &cancel);
    std::vector<core::LayoutBlock> laidOut;
    // No styles: every block takes the default style, so the draft alone decides how it looks.
    if (!layout.layoutChunkWindow(blocks, chunkIds, cumulative, std::vector<core::BbifStyleEntry>(),
                                  cfg, &laidOut)) {
        notePreviewYielded(serial);
        return;
    }
    std::vector<core::PageSlice> pages;
    core::Paginator paginator;
    if (previewObsolete(serial)) {
        notePreviewYielded(serial);
        return;
    }
    if (!paginator.buildPages(laidOut, cfg, &pages) || pages.empty()) {
        return;
    }

    QByteArray pixels;
    PreviewAtlas atlas;
    m_previewAtlas = &atlas;
    renderFrame(laidOut, pages[0].lines, cfg, colors, &pixels);
    m_previewAtlas = 0;   // the atlas goes out of scope with this call
    if (previewObsolete(serial)) {
        notePreviewYielded(serial);
        return;
    }
    emit stylePreviewRendered(serial, pixels, cfg.viewportWidth, cfg.viewportHeight);
}

#include "textlayout.h"

#include "fontcatalog.h"
#include "paper.h"
#include "textlayouttypography.h"

#include <sstream>

namespace berryreader {
namespace core {

namespace {

int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

const BbifStyleEntry &lookupStyle(const std::vector<BbifStyleEntry> &styles, unsigned long styleId,
                                  const BbifStyleEntry &fallback)
{
    if (styleId < styles.size() && styles[styleId].styleId == styleId) {
        return styles[styleId];
    }
    for (std::size_t i = 0; i < styles.size(); ++i) {
        if (styles[i].styleId == styleId) {
            return styles[i];
        }
    }
    return fallback;
}

} // namespace

ThemeColors themeColorsFor(const std::string &paper, const std::string &paperCustom)
{
    const PaperColors p = paperColorsFor(paper, paperCustom);
    ThemeColors colors;
    colors.background = p.background;
    colors.foreground = p.foreground;
    colors.muted = p.muted;
    colors.accent = p.accent;
    colors.rule = p.rule;
    return colors;
}

LayoutConfig::LayoutConfig()
    : fontId(kDefaultFontId)
    , fontSize(20)
    , lineHeightPct(155)
    , marginPx(20)
    , align("book")
    , paragraphSpacing("normal")
    , firstLineIndent("book")
    , viewportWidth(600)
    , viewportHeight(800)
    , paged(false)
    , layoutVersion(kLayoutVersion)
{
}

int LayoutConfig::contentWidth() const
{
    const int avail = viewportWidth - 2 * marginPx;
    return avail > 1 ? avail : 1;
}

int LayoutConfig::contentHeight() const
{
    const int avail = viewportHeight - 2 * marginPx;
    return avail > 1 ? avail : 1;
}

LayoutConfig makeLayoutConfig(const std::string &fontId, const ReaderStyle &style,
                              int viewportWidth, int viewportHeight)
{
    const ReaderStyle clamped = clampReaderStyle(style);
    LayoutConfig cfg;
    cfg.fontId = fontId.empty() ? std::string(kDefaultFontId) : fontId;
    cfg.fontSize = clamped.fontSize;
    cfg.lineHeightPct = clamped.lineHeightPct;
    cfg.marginPx = clamped.marginPx;
    cfg.align = clamped.align;
    cfg.paragraphSpacing = clamped.paragraphSpacing;
    cfg.firstLineIndent = clamped.firstLineIndent;
    cfg.viewportWidth = viewportWidth < kMinViewportSide ? kMinViewportSide : viewportWidth;
    cfg.viewportHeight = viewportHeight < kMinViewportSide ? kMinViewportSide : viewportHeight;
    cfg.paged = clamped.paged;
    cfg.layoutVersion = kLayoutVersion;
    return cfg;
}

std::string layoutConfigKey(const std::string &fontId, const ReaderStyle &style,
                            int viewportWidth, int viewportHeight)
{
    const LayoutConfig cfg = makeLayoutConfig(fontId, style, viewportWidth, viewportHeight);
    std::ostringstream os;
    os << fontConfigKey(cfg.fontId, style) << '|'
       << cfg.viewportWidth << 'x' << cfg.viewportHeight
       << "|v" << cfg.layoutVersion;
    return std::string("lk1-") + fnv1a64Hex(os.str());
}

LayoutRun::LayoutRun()
    : xPx(0)
    , widthPx(0)
    , fontIndex(0)
    , pixelSize(0)
    , bold(false)
    , italic(false)
    , underline(false)
    , strike(false)
    , isLink(false)
{
}

LayoutLine::LayoutLine()
    : blockId(0)
    , chapterIndex(0)
    , startCodepoint(0)
    , codepointCount(0)
    , yOffsetPx(0)
    , heightPx(0)
    , baselinePx(0)
    , xOffsetPx(0)
    , widthPx(0)
    , fontPixelSize(0)
    , isImage(false)
    , resourceId(kBbifNoResource)
    , imageWidthPx(0)
    , imageHeightPx(0)
    , isRule(false)
    , isDegradedNotice(false)
    , hasBullet(false)
    , bulletIndentPx(0)
{
}

LayoutBlock::LayoutBlock()
    : blockId(0)
    , chapterIndex(0)
    , chunkId(0)
    , cumCodepoints(0)
    , totalCodepoints(0)
    , type(kBbifBlockParagraph)
    , flags(0)
    , marginTopPx(0)
    , marginBottomPx(0)
    , totalHeightPx(0)
{
}

TextLayout::TextLayout(IBidiAnalyzer *bidi, ILineBreakAnalyzer *lineBreaker, ITextShaper *shaper)
    : m_bidi(bidi)
    , m_lineBreaker(lineBreaker)
    , m_shaper(shaper)
    , m_cancelFn(0)
    , m_cancelContext(0)
{
}

void TextLayout::setCancelCheck(LayoutCancelFn fn, void *context)
{
    m_cancelFn = fn;
    m_cancelContext = context;
}

void TextLayout::setResourceSizes(const std::vector<LayoutResourceSize> &resources)
{
    m_resources = resources;
}

void TextLayout::setLanguage(const std::string &language)
{
    m_language = language;
}

void TextLayout::findResourceSize(unsigned long resourceId, int *outWidth, int *outHeight) const
{
    for (std::size_t i = 0; i < m_resources.size(); ++i) {
        if (m_resources[i].resourceId == resourceId) {
            *outWidth = m_resources[i].width;
            *outHeight = m_resources[i].height;
            return;
        }
    }
    *outWidth = 0;
    *outHeight = 0;
}

bool TextLayout::layoutImageBlock(const BbifBlockData &block, const LayoutConfig &config,
                                  LayoutBlock *out) const
{
    const int maxW = config.contentWidth();
    const int maxH = clampInt(config.contentHeight() - config.fontSize, 40, config.contentHeight());
    int srcW = 0;
    int srcH = 0;
    findResourceSize(block.resourceId, &srcW, &srcH);
    if (srcW <= 0 || srcH <= 0) {
        srcW = maxW / 2;
        srcH = maxH / 3;
    }
    int drawW = srcW;
    int drawH = srcH;
    if (drawW > maxW) {
        drawH = clampInt(static_cast<int>((static_cast<long>(drawH) * maxW) / drawW), 16, maxH);
        drawW = maxW;
    }
    if (drawH > maxH) {
        drawW = clampInt(static_cast<int>((static_cast<long>(drawW) * maxH) / drawH), 16, maxW);
        drawH = maxH;
    }
    LayoutLine line;
    line.blockId = block.blockId;
    line.chapterIndex = block.chapterIndex;
    line.startCodepoint = 0;
    line.codepointCount = block.codepointCount;
    line.yOffsetPx = 0;
    line.heightPx = drawH;
    line.baselinePx = drawH;
    line.xOffsetPx = (maxW - drawW) / 2;
    line.widthPx = drawW;
    line.isImage = true;
    line.resourceId = block.resourceId;
    line.imageWidthPx = drawW;
    line.imageHeightPx = drawH;
    out->marginTopPx = config.fontSize / 2;
    out->marginBottomPx = config.fontSize / 2;
    out->totalHeightPx = drawH;
    out->lines.push_back(line);
    return true;
}

bool TextLayout::layoutTextBlock(const BbifBlockData &block,
                                 const std::vector<BbifStyleEntry> &styles,
                                 const BbifStyleEntry &blockStyle, const LayoutConfig &config,
                                 bool isContinuation, bool nextIsContinuation,
                                 LayoutBlock *out) const
{
    const BlockTypography typo = computeBlockTypography(block, blockStyle, config, isContinuation,
                                                   nextIsContinuation);
    out->marginTopPx = typo.marginTopPx;
    out->marginBottomPx = typo.marginBottomPx;
    if (block.text.empty()) {
        out->totalHeightPx = 0;
        return true;
    }
    if (!buildWrappedTextLines(block, styles, typo, config.contentWidth(), config.fontId,
                               m_language, m_bidi, m_lineBreaker, m_shaper, &out->lines)) {
        return false;
    }
    if (!out->lines.empty()) {
        const LayoutLine &last = out->lines.back();
        out->totalHeightPx = last.yOffsetPx + last.heightPx;
    }
    return true;
}

bool TextLayout::layoutBlock(const BbifBlockData &block, const std::vector<BbifStyleEntry> &styles,
                             const LayoutConfig &config, bool prevContinues,
                             bool nextIsContinuation, unsigned long chunkId,
                             unsigned long cumCodepoints, LayoutBlock *out) const
{
    if (out == 0) {
        return false;
    }
    *out = LayoutBlock();
    out->blockId = block.blockId;
    out->chapterIndex = block.chapterIndex;
    out->chunkId = chunkId;
    out->cumCodepoints = cumCodepoints;
    out->totalCodepoints = block.codepointCount > 0 ? block.codepointCount
        : static_cast<unsigned long>(codepointCount(block.text));
    out->type = block.type;
    out->flags = block.flags;

    if (block.type == kBbifBlockHorizontalRule) {
        LayoutLine line;
        line.blockId = block.blockId;
        line.chapterIndex = block.chapterIndex;
        line.startCodepoint = 0;
        line.codepointCount = out->totalCodepoints;
        line.yOffsetPx = 0;
        line.heightPx = clampInt(config.fontSize, 12, 36);
        line.baselinePx = line.heightPx / 2;
        line.xOffsetPx = 0;
        line.widthPx = config.contentWidth();
        line.isRule = true;
        out->marginTopPx = config.fontSize / 3;
        out->marginBottomPx = config.fontSize / 3;
        out->totalHeightPx = line.heightPx;
        out->lines.push_back(line);
        return true;
    }
    if (block.type == kBbifBlockImage && block.resourceId != kBbifNoResource) {
        return layoutImageBlock(block, config, out);
    }

    const BbifStyleEntry defaultStyle;
    const BbifStyleEntry &style = lookupStyle(styles, block.styleId, defaultStyle);
    const bool isContinuation = prevContinues || ((block.flags & kBlockContinuation) != 0);
    return layoutTextBlock(block, styles, style, config, isContinuation, nextIsContinuation, out);
}

bool TextLayout::layoutChunkWindow(const std::vector<BbifBlockData> &blocks,
                                   const std::vector<unsigned long> &chunkIds,
                                   const std::vector<unsigned long> &cumCodepoints,
                                   const std::vector<BbifStyleEntry> &styles,
                                   const LayoutConfig &config,
                                   std::vector<LayoutBlock> *outBlocks) const
{
    if (outBlocks == 0) {
        return false;
    }
    outBlocks->clear();
    outBlocks->reserve(blocks.size());
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (m_cancelFn != 0 && m_cancelFn(m_cancelContext)) {
            outBlocks->clear();
            return false;
        }
        const bool isCont = (blocks[i].flags & kBlockContinuation) != 0;
        const bool nextIsCont = (i + 1 < blocks.size()) &&
                                ((blocks[i + 1].flags & kBlockContinuation) != 0) &&
                                (blocks[i + 1].chapterIndex == blocks[i].chapterIndex);
        const unsigned long chunkId = i < chunkIds.size() ? chunkIds[i] : 0UL;
        const unsigned long cumCp = i < cumCodepoints.size() ? cumCodepoints[i] : 0UL;
        LayoutBlock laidOut;
        if (!layoutBlock(blocks[i], styles, config, isCont, nextIsCont, chunkId, cumCp, &laidOut)) {
            outBlocks->clear();
            return false;
        }
        outBlocks->push_back(laidOut);
    }
    return true;
}

} // namespace core
} // namespace berryreader

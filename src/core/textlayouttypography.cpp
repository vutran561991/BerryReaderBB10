// Typography of one layout block: pixel sizes, indents, margins, alignment and flags from the block
// type, its style entry and the reader's settings (split out of textlayout.cpp to keep that file
// under the size limit; behaviour unchanged). Platform-independent core: standard C++03 only.
#include "textlayouttypography.h"

namespace berryreader {
namespace core {

namespace {

int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int scaleEm100(int em100, int fontSize)
{
    const long scaled = (static_cast<long>(em100) * static_cast<long>(fontSize)) / 100L;
    return static_cast<int>(scaled);
}

bool isBodyBlockType(BbifBlockType type)
{
    return type == kBbifBlockParagraph || type == kBbifBlockListItem || type == kBbifBlockQuote;
}

/**
 * Gap between body paragraphs the user chose, in px; -1 for "normal", which keeps the book's own
 * gaps (today's default: top font/3, bottom font/2, CSS margins honoured).
 */
int userParagraphGapPx(const LayoutConfig &config)
{
    if (config.paragraphSpacing == "compact") {
        return config.fontSize * 25 / 100;
    }
    if (config.paragraphSpacing == "open") {
        return config.fontSize;
    }
    return -1;
}

/** First-line indent the user chose, in px; -1 for "book" (the CSS value stays). */
int userFirstLineIndentPx(const LayoutConfig &config)
{
    if (config.firstLineIndent == "none") {
        return 0;
    }
    if (config.firstLineIndent == "1em") {
        return config.fontSize;
    }
    if (config.firstLineIndent == "1.5em") {
        return config.fontSize * 3 / 2;
    }
    return -1;
}

unsigned char resolveAlignment(const LayoutConfig &config, BbifBlockType type,
                               const BbifStyleEntry &style)
{
    const bool isBodyBlock = isBodyBlockType(type);
    if (isBodyBlock && config.align == "left") {
        return kBbifAlignLeft;
    }
    if (isBodyBlock && config.align == "justify") {
        return kBbifAlignJustify;
    }
    if (style.textAlign == kBbifAlignInherit) {
        return kBbifAlignLeft;
    }
    return style.textAlign;
}

} // namespace

/** Typography of one block (see textlayouttypography.h). */
BlockTypography computeBlockTypography(const BbifBlockData &block, const BbifStyleEntry &style,
                                  const LayoutConfig &config, bool isContinuation,
                                  bool nextIsContinuation)
{
    BlockTypography typo;
    int pct = 100;
    bool headingBold = false;
    switch (block.type) {
    case kBbifBlockHeading1: pct = 135; headingBold = true; break;
    case kBbifBlockHeading2: pct = 122; headingBold = true; break;
    case kBbifBlockHeading3: pct = 112; headingBold = true; break;
    case kBbifBlockHeading4:
    case kBbifBlockHeading5:
    case kBbifBlockHeading6: pct = 105; headingBold = true; break;
    case kBbifBlockPreformatted: pct = 90; break;
    case kBbifBlockTableFallbackNotice: pct = 92; break;
    default: break;
    }
    if (style.fontSizePct > 0) {
        pct = static_cast<int>(clampInt(static_cast<int>(style.fontSizePct), 50, 250));
    }
    typo.pixelSize = clampInt((config.fontSize * pct + 50) / 100, 8, 96);

    int lhPct = config.lineHeightPct;
    if (style.lineHeightPct > 0) {
        lhPct = clampInt(static_cast<int>(style.lineHeightPct), 100, 300);
    }
    typo.lineHeightPx = clampInt((typo.pixelSize * lhPct + 50) / 100, typo.pixelSize + 2,
                                 typo.pixelSize * 4);
    typo.ascentPx = clampInt((typo.pixelSize * 80 + 50) / 100, 1, typo.lineHeightPx);

    int baseIndent = 0;
    if (block.type == kBbifBlockQuote || block.type == kBbifBlockListItem) {
        baseIndent += config.fontSize;
    }
    if (block.type == kBbifBlockTableFallbackNotice) {
        baseIndent += clampInt(config.fontSize / 2, 6, 24);
    }
    if (style.marginLeftEm100 > 0) {
        baseIndent += clampInt(scaleEm100(style.marginLeftEm100, config.fontSize), 0,
                               config.contentWidth() / 2);
    }
    typo.indentPx = clampInt(baseIndent, 0, config.contentWidth() / 2);

    // Continuation blocks never re-indent or add top paragraph spacing.
    if (isContinuation) {
        typo.firstLineIndentPx = 0;
        typo.marginTopPx = 0;
    } else {
        int indentPx = scaleEm100(style.textIndentEm100, config.fontSize);
        const int userIndentPx = userFirstLineIndentPx(config);
        if (isBodyBlockType(block.type) && userIndentPx >= 0) {
            indentPx = userIndentPx;  // the reader's choice beats the book CSS
        }
        typo.firstLineIndentPx = clampInt(indentPx, 0, config.contentWidth() / 3);
        int topPx = config.fontSize / 3;
        if (headingBold) {
            topPx = config.fontSize * 2 / 3;
        }
        if (style.marginTopEm100 > 0) {
            topPx = scaleEm100(style.marginTopEm100, config.fontSize);
        }
        // The paginator draws max(previous bottom, next top) between blocks, so giving body blocks
        // the same value on both sides makes the visible gap exactly the chosen one.
        if (isBodyBlockType(block.type) && userParagraphGapPx(config) >= 0) {
            topPx = userParagraphGapPx(config);
        }
        typo.marginTopPx = clampInt(topPx, 0, config.fontSize * 3);
    }

    if (nextIsContinuation) {
        typo.marginBottomPx = 0;
    } else {
        int bottomPx = config.fontSize / 2;
        if (style.marginBottomEm100 > 0) {
            bottomPx = scaleEm100(style.marginBottomEm100, config.fontSize);
        }
        if (isBodyBlockType(block.type) && userParagraphGapPx(config) >= 0) {
            bottomPx = userParagraphGapPx(config);
        }
        typo.marginBottomPx = clampInt(bottomPx, 0, config.fontSize * 3);
    }

    typo.align = resolveAlignment(config, block.type, style);
    typo.defaultBold = headingBold || (style.fontWeight != 0);
    typo.defaultItalic = (style.fontStyle != 0) || (block.type == kBbifBlockQuote);
    typo.hasBullet = (block.type == kBbifBlockListItem) && !isContinuation;
    typo.isDegradedNotice = (block.type == kBbifBlockTableFallbackNotice) ||
                            ((block.flags & kBlockDegraded) != 0);
    typo.preserveNewlines = (block.type == kBbifBlockPreformatted);
    return typo;
}

} // namespace core
} // namespace berryreader

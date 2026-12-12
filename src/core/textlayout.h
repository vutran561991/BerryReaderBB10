#ifndef BERRYREADER_CORE_TEXTLAYOUT_H
#define BERRYREADER_CORE_TEXTLAYOUT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10, FreeType, HarfBuzz or ICU
// headers). Active-chunk layout engine consuming ITextShaper, IBidiAnalyzer,
// and ILineBreakAnalyzer.

#include <cstddef>
#include <string>
#include <vector>

#include "bbifformat.h"
#include "readercommand.h"
#include "textshaping.h"

namespace berryreader {
namespace core {

/**
 * Current layout geometry algorithm version (included in layoutConfigKey). 2: user paragraph
 * spacing and first-line indent; old *.blc layout caches are never reused.
 */
const int kLayoutVersion = 2;

/** Maximum text bytes laid out in one block before internal grapheme-safe subdivision. */
const std::size_t kMaxLayoutSubdivideBytes = 8192;

/** Minimum viewport dimension accepted by LayoutConfig. */
const int kMinViewportSide = 16;

/** Colour palette of the reading paper; excluded from layoutConfigKey so a paper change never reflows. */
struct ThemeColors {
    RenderColor background;
    RenderColor foreground;
    RenderColor muted;
    RenderColor accent;
    RenderColor rule;
};

/**
 * Returns the colours of a paper ("classic" default, "warm", "white", "night", "custom"; the legacy
 * theme ids sepia, light and dark are accepted). See core::paperColorsFor for the custom rules.
 * @param paper       stored paper id
 * @param paperCustom stored custom pair, read only when `paper` is "custom"
 */
ThemeColors themeColorsFor(const std::string &paper,
                           const std::string &paperCustom = std::string());

/** Geometry-affecting layout parameters (excludes paper colors). */
struct LayoutConfig {
    LayoutConfig();

    std::string fontId;
    int fontSize;        ///< Clamped 12..60.
    int lineHeightPct;   ///< Clamped 100..250.
    int marginPx;        ///< Clamped 0..80.
    std::string align;   ///< "book", "left", or "justify".
    std::string paragraphSpacing; ///< "compact", "normal" (book gaps), or "open". compact: 25% of the font size; normal: the book's own gaps; open: 100%.
    std::string firstLineIndent;  ///< "book" (CSS), "none", "1em", or "1.5em".
    int viewportWidth;   ///< Pixels, >= kMinViewportSide.
    int viewportHeight;  ///< Pixels, >= kMinViewportSide.
    bool paged;
    int layoutVersion;

    /** Width available for text lines after left and right margins. */
    int contentWidth() const;
    /** Height available for content on one page after top and bottom margins. */
    int contentHeight() const;
};

/** Builds a clamped LayoutConfig from a ReaderStyle and viewport dimensions. */
LayoutConfig makeLayoutConfig(const std::string &fontId, const ReaderStyle &style,
                              int viewportWidth, int viewportHeight);

/**
 * Geometry cache key extending fontConfigKey() with viewport dimensions and kLayoutVersion.
 * Paper colors are intentionally excluded so colour-only paper switches never invalidate layout;
 * paragraph spacing and first-line indent (through fontConfigKey) and kLayoutVersion are included.
 * @return "lk1-" followed by 16 lower-case hex digits.
 */
std::string layoutConfigKey(const std::string &fontId, const ReaderStyle &style,
                            int viewportWidth, int viewportHeight);

/** Optional image dimensions from BbifManifest::resources for scaling image blocks without Qt. */
struct LayoutResourceSize {
    LayoutResourceSize() : resourceId(0), width(0), height(0) {}
    LayoutResourceSize(unsigned long id, int w, int h) : resourceId(id), width(w), height(h) {}

    unsigned long resourceId;
    int width;
    int height;
};

/** One shaped glyph run positioned on a line in visual order. */
struct LayoutRun {
    LayoutRun();

    int xPx;
    int widthPx;
    int fontIndex;
    int pixelSize;
    bool bold;
    bool italic;
    bool underline;
    bool strike;
    bool isLink;
    std::vector<ShapedGlyph> glyphs;
};

/** One laid-out horizontal line (or image/rule box) inside a LayoutBlock. */
struct LayoutLine {
    LayoutLine();

    unsigned long blockId;
    unsigned long chapterIndex;
    unsigned long startCodepoint;  ///< Code-point offset relative to the owning block.
    unsigned long codepointCount;  ///< Code points covered by this line (contiguous, zero loss).
    int yOffsetPx;                 ///< Top of this line relative to the block's first line.
    int heightPx;
    int baselinePx;
    int xOffsetPx;                 ///< Left edge relative to content left (marginPx).
    int widthPx;
    int fontPixelSize;
    bool isImage;
    unsigned long resourceId;
    int imageWidthPx;
    int imageHeightPx;
    bool isRule;
    bool isDegradedNotice;
    bool hasBullet;
    int bulletIndentPx;
    std::vector<LayoutRun> runs;
};

/** Laid-out geometry of one BBIF block. */
struct LayoutBlock {
    LayoutBlock();

    unsigned long blockId;
    unsigned long chapterIndex;
    unsigned long chunkId;
    unsigned long cumCodepoints;   ///< Cumulative chapter code points at block start.
    unsigned long totalCodepoints;
    BbifBlockType type;
    unsigned int flags;
    int marginTopPx;
    int marginBottomPx;
    int totalHeightPx;             ///< Lines height (margins applied between adjacent blocks).
    std::vector<LayoutLine> lines;
};

/**
 * Cancellation poll of TextLayout::layoutChunkWindow: returns true when the work
 * should stop (a speculative preload yielding to a visible page).
 */
typedef bool (*LayoutCancelFn)(void *context);

/**
 * Active-chunk layout engine (C++03). Shapes and wraps BBIF blocks using injected
 * IBidiAnalyzer, ILineBreakAnalyzer, and ITextShaper implementations, preserving
 * continuation state across chunk boundaries and subdividing oversized blocks cleanly.
 */
class TextLayout
{
public:
    TextLayout(IBidiAnalyzer *bidi, ILineBreakAnalyzer *lineBreaker, ITextShaper *shaper);

    /** Sets optional resource dimensions used to size kBbifBlockImage blocks. */
    void setResourceSizes(const std::vector<LayoutResourceSize> &resources);

    /** Sets optional BCP 47 language tag passed in ShapeRequest. */
    void setLanguage(const std::string &language);

    /**
     * Sets an optional cancellation poll that layoutChunkWindow() calls before every block. When
     * it returns true the layout stops, clears its output and returns false. Without it (or
     * with a null function) the layout always runs to the end.
     */
    void setCancelCheck(LayoutCancelFn fn, void *context);

    /**
     * Lays out one BBIF block.
     * @param prevContinues       true when the preceding block ends mid-paragraph (kBlockContinuation next)
     * @param nextIsContinuation  true when the following block has kBlockContinuation set
     */
    bool layoutBlock(const BbifBlockData &block, const std::vector<BbifStyleEntry> &styles,
                     const LayoutConfig &config, bool prevContinues, bool nextIsContinuation,
                     unsigned long chunkId, unsigned long cumCodepoints, LayoutBlock *out) const;

    /**
     * Lays out a contiguous window of BBIF blocks (typically `[chunk-1, chunk, chunk+1]`),
     * automatically linking kBlockContinuation flags across chunk boundaries.
     */
    bool layoutChunkWindow(const std::vector<BbifBlockData> &blocks,
                           const std::vector<unsigned long> &chunkIds,
                           const std::vector<unsigned long> &cumCodepoints,
                           const std::vector<BbifStyleEntry> &styles,
                           const LayoutConfig &config,
                           std::vector<LayoutBlock> *outBlocks) const;

private:
    bool layoutTextBlock(const BbifBlockData &block, const std::vector<BbifStyleEntry> &styles,
                         const BbifStyleEntry &blockStyle, const LayoutConfig &config,
                         bool isContinuation, bool nextIsContinuation, LayoutBlock *out) const;
    bool layoutImageBlock(const BbifBlockData &block, const LayoutConfig &config,
                          LayoutBlock *out) const;
    void findResourceSize(unsigned long resourceId, int *outWidth, int *outHeight) const;

    IBidiAnalyzer *m_bidi;
    ILineBreakAnalyzer *m_lineBreaker;
    ITextShaper *m_shaper;
    std::vector<LayoutResourceSize> m_resources;
    std::string m_language;
    LayoutCancelFn m_cancelFn;
    void *m_cancelContext;
};

/** Internal line-wrapping helper implemented in textlayoutlines.cpp. */
struct BlockTypography {
    int pixelSize;
    int lineHeightPx;
    int ascentPx;
    int indentPx;
    int firstLineIndentPx;
    int marginTopPx;
    int marginBottomPx;
    unsigned char align;
    bool defaultBold;
    bool defaultItalic;
    bool hasBullet;
    bool isDegradedNotice;
    bool preserveNewlines;
};

/** Builds wrapped LayoutLines for a text block (implemented in textlayoutlines.cpp). */
bool buildWrappedTextLines(const BbifBlockData &block, const std::vector<BbifStyleEntry> &styles,
                           const BlockTypography &typo, int contentWidth,
                           const std::string &fontId, const std::string &language,
                           IBidiAnalyzer *bidi, ILineBreakAnalyzer *lineBreaker,
                           ITextShaper *shaper, std::vector<LayoutLine> *outLines);

} // namespace core
} // namespace berryreader

#endif

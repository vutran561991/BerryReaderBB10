#ifndef BERRYREADER_CORE_TEXTSHAPING_H
#define BERRYREADER_CORE_TEXTSHAPING_H

// Platform-independent core: standard C++03 only (no Qt, no BB10, FreeType, HarfBuzz or ICU
// headers). The types and interfaces the native text stack works with.
// The implementations that need FreeType, HarfBuzz or ICU live in src/platform/.
//
// Offsets: inside the shaping stack every text offset is a UTF-8 byte offset into the
// paragraph string (HarfBuzz clusters with hb_buffer_add_utf8 are byte offsets too). Stored
// reading positions use Unicode code points (BBIF offset_unit "codepoint"); convert with
// codepointIndexForByte / byteOffsetForCodepoint.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Direction of a run of text. */
enum TextDirection {
    kLeftToRight = 0,
    kRightToLeft = 1
};

/** Highest embedding level a bidi analyser may report (UAX #9 max_depth 125, plus one). */
const unsigned int kMaxBidiLevel = 126;

/** U+FFFD, used for every invalid or truncated UTF-8 sequence. */
const unsigned long kReplacementCharacter = 0xFFFDUL;

/** Straight (not premultiplied) 8-bit RGBA colour. */
struct RenderColor {
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char alpha;

    RenderColor() : red(0), green(0), blue(0), alpha(255) {}
    RenderColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a = 255)
        : red(r), green(g), blue(b), alpha(a) {}

    /** The colour with red, green and blue multiplied by alpha (rounded), as surfaces store it. */
    RenderColor premultiplied() const;

    bool operator==(const RenderColor &other) const;
    bool operator!=(const RenderColor &other) const { return !(*this == other); }
};

/**
 * A run of text with one bidi level and one script, in logical order. `start`/`length` are
 * UTF-8 byte offsets into the analysed paragraph.
 */
struct ScriptRun {
    std::size_t start;
    std::size_t length;
    /** ISO 15924 tag packed big-endian ('Latn' = 0x4C61746E); 0 when unknown or common. */
    unsigned long script;
    /** Embedding level: even = left to right, odd = right to left. */
    unsigned char bidiLevel;

    ScriptRun() : start(0), length(0), script(0), bidiLevel(0) {}
    ScriptRun(std::size_t s, std::size_t len, unsigned long sc, unsigned char level)
        : start(s), length(len), script(sc), bidiLevel(level) {}

    TextDirection direction() const { return (bidiLevel & 1) ? kRightToLeft : kLeftToRight; }
};

/**
 * One positioned glyph. Advances and offsets are 26.6 fixed point pixels (64 = 1 pixel), as
 * HarfBuzz reports them for a FreeType font; `cluster` is the UTF-8 byte offset of the first
 * character the glyph belongs to.
 */
struct ShapedGlyph {
    unsigned long glyphId;
    std::size_t cluster;
    long xAdvance;
    long yAdvance;
    long xOffset;
    long yOffset;

    ShapedGlyph() : glyphId(0), cluster(0), xAdvance(0), yAdvance(0), xOffset(0), yOffset(0) {}
};

/** The glyphs of one ScriptRun shaped with one font, in visual order for the run direction. */
struct ShapedRun {
    ScriptRun source;
    /** Index of the font in the fallback chain that shaped the run (0 = requested font). */
    int fontIndex;
    std::vector<ShapedGlyph> glyphs;

    ShapedRun() : fontIndex(0) {}

    /** Sum of the glyph x advances, 26.6 fixed point. */
    long totalAdvance() const;
    /** True when a glyph has id 0 (.notdef): the font lacks a character of the run. */
    bool hasMissingGlyph() const;
};

/** A place where a line may end, as a UTF-8 byte offset (the line ends before `offset`). */
struct LineBreak {
    std::size_t offset;
    /** True for a forced break (line feed, paragraph separator). */
    bool mandatory;

    LineBreak() : offset(0), mandatory(false) {}
    LineBreak(std::size_t o, bool m) : offset(o), mandatory(m) {}
};

/** What the shaper is asked to use. */
struct ShapeRequest {
    /** Stable font ID (core::fontcatalog), e.g. "literata" or "custom-<hash>". */
    std::string fontId;
    /** Pixel size of the em square. */
    int pixelSize;
    /** BCP 47 language tag of the text ("vi", "en"); empty when unknown. */
    std::string language;
    bool bold;
    bool italic;

    ShapeRequest() : pixelSize(0), bold(false), italic(false) {}
};

/** Splits a paragraph into bidi + script runs (logical order). */
class IBidiAnalyzer
{
public:
    virtual ~IBidiAnalyzer() {}
    /**
     * @param utf8 one paragraph of UTF-8 text
     * @param base direction of the paragraph (the reading direction of the book)
     * @param runs receives the runs in logical order, covering the text without gaps
     * @return false when the text could not be analysed (runs is then empty)
     */
    virtual bool analyze(const std::string &utf8, TextDirection base,
                         std::vector<ScriptRun> *runs) = 0;
};

/** Finds the line break opportunities of a paragraph. */
class ILineBreakAnalyzer
{
public:
    virtual ~ILineBreakAnalyzer() {}
    /**
     * @param utf8 one paragraph of UTF-8 text
     * @param breaks receives the opportunities in increasing order; the end of the text is
     *        always the last entry
     * @return false when the text could not be analysed
     */
    virtual bool findBreaks(const std::string &utf8, std::vector<LineBreak> *breaks) = 0;
};

/** Shapes one run with a font and its fallback chain. */
class ITextShaper
{
public:
    virtual ~ITextShaper() {}
    /**
     * @param utf8 the whole paragraph (context for the shaper)
     * @param run the part of `utf8` to shape
     * @param request font, size and language
     * @param out receives the glyphs; cleared first
     * @return false when no font of the chain could be loaded
     */
    virtual bool shape(const std::string &utf8, const ScriptRun &run,
                       const ShapeRequest &request, ShapedRun *out) = 0;
};

/** Identifies one rasterised glyph in an atlas. */
struct GlyphKey {
    int fontIndex;
    unsigned long glyphId;
    int pixelSize;

    GlyphKey() : fontIndex(0), glyphId(0), pixelSize(0) {}
    GlyphKey(int f, unsigned long g, int s) : fontIndex(f), glyphId(g), pixelSize(s) {}
    bool operator<(const GlyphKey &other) const;
    bool operator==(const GlyphKey &other) const;
};

/** A rectangle in an atlas texture, in pixels. */
struct AtlasRegion {
    int x;
    int y;
    int width;
    int height;

    AtlasRegion() : x(0), y(0), width(0), height(0) {}
    AtlasRegion(int ax, int ay, int w, int h) : x(ax), y(ay), width(w), height(h) {}
};

/** Space bookkeeping of a glyph atlas (the pixels live in the surface). */
class IGlyphAtlas
{
public:
    virtual ~IGlyphAtlas() {}
    /** @return true and fills `region` when the glyph is already placed. */
    virtual bool find(const GlyphKey &key, AtlasRegion *region) const = 0;
    /**
     * Places a glyph of `width` x `height` pixels.
     * @return false when it does not fit (the caller clears the atlas and starts again)
     */
    virtual bool insert(const GlyphKey &key, int width, int height, AtlasRegion *region) = 0;
    /** Forgets every placement. */
    virtual void clear() = 0;
};

// ---- UTF-8 and code points -------------------------------------------------------------

/**
 * Decodes the code point at `*pos` and advances `*pos` past it. An invalid, overlong,
 * surrogate or truncated sequence yields U+FFFD and advances by one byte.
 * @return false when `*pos` is at or past the end
 */
bool decodeUtf8(const std::string &text, std::size_t *pos, unsigned long *codepoint);

/** Appends the UTF-8 form of `codepoint` (U+FFFD for surrogates and values above U+10FFFF). */
void appendUtf8(std::string *out, unsigned long codepoint);

/** Number of code points (each invalid byte counts as one U+FFFD). */
std::size_t codepointCount(const std::string &text);

/** Byte offset of code point `index`; the text size when `index` is at or past the end. */
std::size_t byteOffsetForCodepoint(const std::string &text, std::size_t index);

/** Number of code points that start before `byteOffset` (clamped to the text). */
std::size_t codepointIndexForByte(const std::string &text, std::size_t byteOffset);

/**
 * Converts to UTF-16 for ICU. `unitToByte` (optional) receives, for each UTF-16 unit plus one
 * entry for the end, the UTF-8 byte offset of the code point it belongs to.
 */
void utf8ToUtf16(const std::string &text, std::vector<unsigned short> *units,
                 std::vector<std::size_t> *unitToByte);

// ---- Clusters (approximate grapheme boundaries) --------------------------------------

/**
 * True for code points that never start a cluster: combining marks (the general Unicode
 * blocks plus the Hebrew, Arabic and Thai marks), variation selectors, ZWJ and the emoji
 * skin tone modifiers. An approximation of UAX #29 for safe splits; ICU's character
 * break iterator is the authority on the device.
 */
bool isClusterExtender(unsigned long codepoint);

/** True when a cluster may start at `byteOffset` (0 and the end are always boundaries). */
bool isClusterBoundary(const std::string &text, std::size_t byteOffset);

/** First cluster boundary after `byteOffset` (the text size at the end). */
std::size_t nextClusterBoundary(const std::string &text, std::size_t byteOffset);

/** Last cluster boundary before `byteOffset` (0 at the start). */
std::size_t previousClusterBoundary(const std::string &text, std::size_t byteOffset);

/** `byteOffset` when it is a boundary, otherwise the previous boundary (never splits a cluster). */
std::size_t clampToClusterBoundary(const std::string &text, std::size_t byteOffset);

// ---- Bidi ------------------------------------------------------------------------------

/**
 * UAX #9 rule L2: the visual order of items (runs or characters) with the given embedding
 * levels, from the highest level down to the lowest odd level each maximal sequence at that
 * level or above is reversed. `visualOrder` receives logical indexes in visual order.
 * Levels above kMaxBidiLevel are treated as kMaxBidiLevel.
 */
void reorderVisual(const std::vector<unsigned char> &levels, std::vector<std::size_t> *visualOrder);

/** Packs a four-letter ISO 15924 tag ("Latn") as ScriptRun::script; 0 for anything else. */
unsigned long scriptTag(const char *tag);

} // namespace core
} // namespace berryreader

#endif

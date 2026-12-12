#ifndef BERRYREADER_CORE_READERCOMMAND_H
#define BERRYREADER_CORE_READERCOMMAND_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

namespace berryreader {
namespace core {

/** Presentation settings of the reader (typography, paper, mode). */
struct ReaderStyle {
    ReaderStyle();

    int fontSize;        ///< CSS px, 12..60.
    std::string paper;   ///< "classic", "warm", "white", "night" or "custom"; colour only, never part of a layout key.
    std::string paperCustom; ///< "bg=#RRGGBB;fg=#RRGGBB" (a readable pair) or empty; drawn when paper is "custom".
    int lineHeightPct;   ///< Line height in percent of the font size, 100..250.
    int marginPx;        ///< Page margin in CSS px, 0..80.
    std::string align;   ///< "book" (the book's own alignment), "left" or "justify".
    /// "compact", "normal" or "open": gap between body paragraphs of 25%, 50% or 100% of the font
    /// size. "normal" keeps the book's own gaps (today's default), the other two override them.
    std::string paragraphSpacing;
    /// "book" (the book's CSS), "none", "1em" or "1.5em"; any value but "book" overrides the book.
    std::string firstLineIndent;
    bool paged;          ///< true: page mode (columns); false: scroll mode.
};

/** Bounds of the reading font size. */
const int kReaderMinFont = 12;
const int kReaderMaxFont = 60;

/**
 * Returns a copy with every field forced into its allowed range: an unknown paper becomes
 * "classic" (the legacy theme ids sepia, light and dark map to warm, white and night), an unknown
 * alignment "book", spacing "normal" and indent "book". A custom pair that is malformed or below
 * the readable contrast is dropped, and paper "custom" without a usable pair becomes "classic".
 */
ReaderStyle clampReaderStyle(const ReaderStyle &style);

/**
 * Key of everything that changes the text layout: the resolved font
 * ID, size, line spacing, margins, alignment, paragraph spacing and first-line indent (not the
 * paper, the custom colours or the mode). The layout caches key on it (through layoutConfigKey).
 * It is stored with the reading position, bookmarks and preferences as information only: reading
 * positions are logical anchors and nothing reads the stored key back, so a changed key is never
 * a position error.
 * @return "fk2-" followed by 16 lower-case hex digits (64-bit FNV-1a of the clamped values)
 */
std::string fontConfigKey(const std::string &fontId, const ReaderStyle &style);

/** 64-bit FNV-1a of `text` as 16 lower-case hex digits (exposed for tests). */
std::string fnv1a64Hex(const std::string &text);

/**
 * A style read back from stored text (preferences). Each number must be plain decimal digits;
 * a missing, damaged or out-of-range value keeps the default (ReaderStyle()) or is clamped.
 * `paper` takes a paper id or a legacy theme id (sepia -> warm, light -> white, dark -> night).
 * The last three are optional so older callers keep working; empty keeps the default.
 * `paged` is not part of the style text and stays false.
 */
ReaderStyle readerStyleFromText(const std::string &fontSize, const std::string &lineHeightPct,
                                const std::string &marginPx, const std::string &align,
                                const std::string &paper,
                                const std::string &paragraphSpacing = std::string(),
                                const std::string &firstLineIndent = std::string(),
                                const std::string &paperCustom = std::string());

} // namespace core
} // namespace berryreader

#endif

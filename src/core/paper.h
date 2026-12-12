#ifndef BERRYREADER_CORE_PAPER_H
#define BERRYREADER_CORE_PAPER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Reading paper: the four built-in palettes (Classic, Warm, White, Night), the
// custom background/text pair with its derived colours, and the WCAG contrast check that gates
// Apply. Paper is colour only: it is never part of a layout key, so changing it never reflows.

#include <string>

#include "textshaping.h"

namespace berryreader {
namespace core {

/** Contrast ratio (WCAG) the reading text needs against its background. */
const double kMinReadableContrast = 4.5;

/** The paper choices; the stored ids are "classic", "warm", "white", "night" and "custom". */
enum PaperId {
    kPaperClassic = 0,
    kPaperWarm,
    kPaperWhite,
    kPaperNight,
    kPaperCustom
};

/** The colours of one paper. `accent` is for links, `rule` for separators. */
struct PaperColors {
    RenderColor background;
    RenderColor foreground;
    RenderColor muted;
    RenderColor accent;
    RenderColor rule;
};

/** The stored id of a paper ("classic" ... "custom"). */
const char *paperIdName(PaperId id);

/**
 * Maps a stored value to a paper. Accepts the new ids and the legacy theme ids
 * (sepia -> warm, light -> white, dark -> night); anything else is Classic.
 */
PaperId paperFromStored(const std::string &stored);

/** The palette of a built-in paper; Custom has no palette of its own and gives Classic. */
PaperColors paperColors(PaperId id);

/**
 * Parses the stored custom pair, strictly: exactly "bg=#RRGGBB;fg=#RRGGBB" (hex digits in either
 * case, no spaces, no extra text).
 * @return false (outputs untouched) for anything else
 */
bool parseCustom(const std::string &text, RenderColor *background, RenderColor *foreground);

/** The stored form of a custom pair: "bg=#RRGGBB;fg=#RRGGBB" with upper-case hex digits. */
std::string formatCustom(const RenderColor &background, const RenderColor &foreground);

/**
 * Colours derived from a custom pair: muted = 72% text + 28% background (the text colour when
 * that would fall below the readable contrast), rule = 15% text + 85% background, accent = text
 * (links are underlined, so no extra hue is needed and the contrast is inherited).
 */
PaperColors deriveCustom(const RenderColor &background, const RenderColor &foreground);

/**
 * The two colours of the Custom paper page from its two controls, both clamped to 0..100:
 * background = lerp(#F1F4F6, #F6EBD3, warmth); text = lerp(#4A4D4A, #1C1C1C, ink), with `ink`
 * raised until the pair is readable (it always is at ink 100).
 * @return the ink value actually used (>= the clamped `ink`)
 */
int customPaperFromControls(int warmth, int ink, RenderColor *background, RenderColor *foreground);

/**
 * Parses the stored positions of the two Custom colours controls, strictly: exactly "w=N;k=N"
 * (w = warmth, k = ink; N a whole number 0..100 in plain decimal, no sign, spaces or leading zeros).
 * @return false (outputs untouched) for anything else
 */
bool parseCustomControls(const std::string &text, int *warmth, int *ink);

/** The stored form of the control positions ("w=N;k=N"), both clamped to 0..100. */
std::string formatCustomControls(int warmth, int ink);

/**
 * The positions to show on the controls for a stored custom pair. `controlsText` is trusted only
 * when it parses and customPaperFromControls() reproduces exactly `pairText` from it (a pair
 * saved by a different formula, edited by hand or recoloured by the contrast raise cannot be
 * turned back into positions, so such positions are unknown, never guessed).
 * @return true and the positions when trusted; false (outputs untouched) otherwise
 */
bool trustedCustomControls(const std::string &controlsText, const std::string &pairText,
                           int *warmth, int *ink);

/**
 * The colours to draw for a stored paper id and custom text. Custom with a missing, malformed or
 * unreadable pair (a hand-edited preference) gives Classic.
 */
PaperColors paperColorsFor(const std::string &storedPaper, const std::string &customText);

/**
 * WCAG contrast ratio of two colours (1.0 .. 21.0), from the relative luminance of the sRGB
 * values; alpha is ignored. Uses floating point, so a ratio within 1e-9 of a limit may differ
 * between platforms.
 */
double contrastRatio(const RenderColor &a, const RenderColor &b);

/** True when `foreground` on `background` reaches kMinReadableContrast. */
bool isReadable(const RenderColor &background, const RenderColor &foreground);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_FONTFACE_H
#define BERRYREADER_CORE_FONTFACE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The files of the selected reading font (only the selected font
// is handed to the renderer, so fonts are never all loaded at once).

#include <string>
#include <vector>

#include "fontcatalog.h"

namespace berryreader {
namespace core {

/** One file of a font family. */
struct FontFace {
    FontFace() : bold(false), italic(false) {}
    FontFace(const std::string &u, bool b, bool i) : url(u), bold(b), italic(i) {}

    std::string url;   ///< file:/// URL of the TTF/OTF file.
    bool bold;
    bool italic;
};

/** The font the reader shows: its ID, its files and the generic fallback family. */
struct FontSelection {
    FontSelection() : fontId(kSystemFontId) {}

    std::string fontId;           ///< Stable font ID (never a path), see fontcatalog.h.
    std::string generic;          ///< "serif" or "sans-serif"; empty for the system font.
    std::vector<FontFace> faces;  ///< Empty for the system font.
};

/**
 * Whether a font URL may be handed to the renderer: "file:///" followed only by letters,
 * digits, '/', '.', '_' and '-', no "..", at most 512 bytes. The app builds these URLs from
 * its own folders and fixed file names, so anything else is a bug or an attack and is refused.
 */
bool isSafeFontUrl(const std::string &url);

/**
 * The selection of a built-in font: four faces under `fontsBaseUrl` (the file:/// URL of the
 * packaged assets/fonts/ folder, ending in '/').
 */
FontSelection builtInFontSelection(const BuiltInFont &font, const std::string &fontsBaseUrl);

/**
 * The selection of a custom font: one file, declared once for every weight and style (the
 * renderer synthesises bold and italic). The generic fallback is serif.
 */
FontSelection customFontSelection(const std::string &fontId, const std::string &fileUrl);

/**
 * The selection made safe: the system font when the ID is unknown, a face URL is unsafe or
 * there are no faces for a non-system font, so nothing unchecked reaches the renderer.
 */
FontSelection safeFontSelection(const FontSelection &selection);

} // namespace core
} // namespace berryreader

#endif

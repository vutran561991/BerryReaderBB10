#ifndef BERRYREADER_CORE_FONTCATALOG_H
#define BERRYREADER_CORE_FONTCATALOG_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Reading fonts: stable font IDs, the built-in fonts shipped
// in assets/fonts/, the fallback chain and the names of custom fonts. A setting stores a font
// ID, never a file path.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** The system font (no font files of our own): the last step of every fallback chain. */
extern const char *const kSystemFontId;
/** Literata: the default reading font, and the fallback of a missing font. */
extern const char *const kDefaultFontId;
/** Prefix of custom font IDs: "custom-" followed by 32 lower-case hex digits. */
extern const char *const kCustomFontPrefix;

/** Most custom fonts a user can import [GUESS: storage and list size]. */
const std::size_t kMaxCustomFonts = 20;

/** One font shipped in assets/fonts/<folder>/: four static TTF faces and OFL.txt. */
struct BuiltInFont {
    const char *id;          ///< Stable font ID, e.g. "literata".
    const char *name;        ///< Family name shown in the UI (a proper name, not translated).
    const char *folder;      ///< Folder under assets/fonts/.
    const char *regular;     ///< File names inside the folder.
    const char *italic;
    const char *bold;
    const char *boldItalic;
    const char *generic;     ///< CSS generic family used when a glyph is missing: serif or sans-serif.
};

/** Number of built-in fonts with files (System default is not one of them). */
std::size_t builtInFontCount();
/** Built-in font `index` (0..builtInFontCount()-1); the first one for an index out of range. */
const BuiltInFont &builtInFontAt(std::size_t index);
/** The built-in font with this ID, or null (also null for kSystemFontId). */
const BuiltInFont *findBuiltInFont(const std::string &fontId);

/** Whether `fontId` is "custom-" plus exactly 32 lower-case hex digits. */
bool isCustomFontId(const std::string &fontId);
/** Whether `fontId` is the system font, a built-in font or a well-formed custom font ID. */
bool isKnownFontId(const std::string &fontId);

/**
 * A custom font ID made from a UUID text ("{xxxxxxxx-xxxx-...}" or plain hex); braces and dashes
 * are dropped and upper case is lowered. Empty when the text is not 32 hex digits.
 */
std::string customFontIdFromUuid(const std::string &uuidText);

/**
 * The font that is really used for a wanted font ID (fallback chain custom -> Literata ->
 * system). `available` lists the IDs whose files are present and valid; the system font
 * is always available.
 *  - the wanted font when it is available;
 *  - otherwise Literata when it is available (a removed or damaged custom font, a missing
 *    built-in, an unknown ID);
 *  - otherwise the system font.
 */
std::string resolveFontId(const std::string &wanted, const std::vector<std::string> &available);

/** Kind of a font file name by its extension (case ignored). */
enum FontFileKind {
    kFontFileNone,
    kFontFileTtf,
    kFontFileOtf
};

/** ".ttf" or ".otf" at the end of `fileName` (case ignored), else kFontFileNone. */
FontFileKind fontFileKind(const std::string &fileName);

/** Stored file name of a custom font in fonts/<fontId>/: "font.ttf" or "font.otf"; empty for none. */
std::string customFontFileName(FontFileKind kind);

/** Longest display name of a custom font, in bytes. */
const std::size_t kMaxFontNameBytes = 64;

/**
 * Display name for an imported font, from its file name: the folder part and the extension are
 * dropped, '_' and '-' become spaces, control characters and runs of spaces collapse, the text
 * is cut to kMaxFontNameBytes on a UTF-8 character boundary. Empty when nothing is left (the UI
 * then shows a generic name).
 */
std::string fontNameFromFileName(const std::string &fileName);

} // namespace core
} // namespace berryreader

#endif

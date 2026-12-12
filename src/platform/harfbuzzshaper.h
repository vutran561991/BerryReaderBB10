#ifndef BERRYREADER_PLATFORM_HARFBUZZSHAPER_H
#define BERRYREADER_PLATFORM_HARFBUZZSHAPER_H

#include <map>
#include <string>
#include <vector>

#include "core/textshaping.h"

struct FT_LibraryRec_;
struct FT_FaceRec_;
struct hb_font_t;

/**
 * ITextShaper on FreeType 2.5.3 (SDK) + the vendored HarfBuzz 2.7.4.
 *
 * Fonts: a font ID (core::fontcatalog) resolves to the regular face file of the font, then the
 * fallback chain custom -> Literata -> Noto Serif -> Noto Sans (duplicates dropped), then the
 * script fallbacks Noto Sans Hebrew and Noto Sans Arabic (regular only, in
 * `assets/fonts/noto-sans-hebrew|arabic/`, not offered in the font list). Built-in
 * files come from the app's `assets/fonts/<folder>/`; custom fonts must be registered with
 * setCustomFontFile() (their path comes from StoragePaths, already validated at import).
 *
 * Fallback is per run: the first font of the chain whose glyphs cover the whole run
 * is used; when none covers it, the font with the fewest missing glyphs (the requested font on
 * a tie), so the caller sees .notdef (glyph 0) instead of dropped text. Splitting a run per
 * cluster between fonts is not done yet.
 *
 * Bounded: at most kMaxCachedFaces FreeType faces stay open (the cache is cleared when full);
 * runs longer than kMaxShapedRunBytes are refused.
 *
 * Not thread-safe (an FT_Library must not be shared between threads): one instance per
 * worker thread, never the UI thread for real books.
 */
class HarfBuzzShaper : public berryreader::core::ITextShaper
{
public:
    /** Faces kept open at once (active font variants + script fallbacks). */
    static const std::size_t kMaxCachedFaces = 16;
    /** Longest run shaped in one call, in UTF-8 bytes (matches the ICU analysers' limit). */
    static const std::size_t kMaxShapedRunBytes = 1024 * 1024;

    /** @param builtInFontsFolder the `assets/fonts` folder of the installed app */
    explicit HarfBuzzShaper(const std::string &builtInFontsFolder);
    ~HarfBuzzShaper();

    /** Registers the file of a custom font ID ("custom-<hex>"); replaces an earlier path. */
    void setCustomFontFile(const std::string &fontId, const std::string &path);

    /** The face files tried for `fontId`, in fallback order. */
    std::vector<std::string> fallbackFiles(const std::string &fontId) const;

    /** Rasterized 8-bit grayscale glyph bitmap returned by rasterizeGlyph(). */
    struct RasterizedGlyph {
        RasterizedGlyph() : width(0), height(0), left(0), top(0) {}
        int width;
        int height;
        int left;
        int top;
        std::vector<unsigned char> mask;
    };

    /**
     * Shapes `run` of `utf8`. `out->fontIndex` is the position in fallbackFiles() of the font
     * used; clusters are UTF-8 byte offsets into `utf8`.
     * @return false when the run is out of range or too long, the pixel size is not 1..512,
     *         or no font of the chain could be opened (see lastError())
     */
    bool shape(const std::string &utf8, const berryreader::core::ScriptRun &run,
               const berryreader::core::ShapeRequest &request, berryreader::core::ShapedRun *out);

    /**
     * Rasterizes `glyphId` from the font at `fontIndex` in the fallback chain for
     * `(fontId, bold, italic)` at `pixelSize`.
     */
    bool rasterizeGlyph(const std::string &fontId, int fontIndex, int pixelSize,
                        bool bold, bool italic, unsigned long glyphId, RasterizedGlyph *out);

    /** Reason of the last failure, in English, without book text. */
    std::string lastError() const { return m_error; }

private:
    HarfBuzzShaper(const HarfBuzzShaper &);
    HarfBuzzShaper &operator=(const HarfBuzzShaper &);

    struct Face {
        FT_FaceRec_ *face;
        hb_font_t *font;
        int pixelSize;
    };

    std::vector<std::string> fallbackFilesFor(const std::string &fontId, bool bold, bool italic) const;

    /** The cached face for `path` at `pixelSize`, opened on first use; 0 when it cannot open. */
    Face *faceFor(const std::string &path, int pixelSize);
    void clearFaces();
    bool shapeWith(Face *face, const std::string &utf8, const berryreader::core::ScriptRun &run,
                   const berryreader::core::ShapeRequest &request,
                   std::vector<berryreader::core::ShapedGlyph> *glyphs);

    std::string m_fontsFolder;
    std::map<std::string, std::string> m_customFiles;
    FT_LibraryRec_ *m_library;
    std::map<std::string, Face> m_faces;
    std::string m_error;
};

#endif

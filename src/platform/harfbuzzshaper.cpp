#include "harfbuzzshaper.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>
#include <hb.h>

#include "core/fontcatalog.h"

using berryreader::core::ScriptRun;
using berryreader::core::ShapedGlyph;
using berryreader::core::ShapedRun;
using berryreader::core::ShapeRequest;

const std::size_t HarfBuzzShaper::kMaxCachedFaces;
const std::size_t HarfBuzzShaper::kMaxShapedRunBytes;

namespace {

const int kMaxPixelSize = 512;

/** Fallback families after the requested font (fontcatalog IDs), in order. */
const char *const kFallbackIds[] = { "literata", "noto-serif", "noto-sans" };

/**
 * Script fallbacks after the reading fonts, relative to the fonts folder: regular faces only,
 * not in the font list (fontcatalog), used only for runs the fonts above cannot cover.
 */
const char *const kScriptFallbackFiles[] = {
    "noto-sans-hebrew/NotoSansHebrew-Regular.ttf",
    "noto-sans-arabic/NotoSansArabic-Regular.ttf"
};

std::size_t missingGlyphs(const std::vector<ShapedGlyph> &glyphs)
{
    std::size_t missing = 0;
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        if (glyphs[i].glyphId == 0) {
            ++missing;
        }
    }
    return missing;
}

} // namespace

HarfBuzzShaper::HarfBuzzShaper(const std::string &builtInFontsFolder)
    : m_fontsFolder(builtInFontsFolder)
    , m_library(0)
{
    FT_Library library = 0;
    if (FT_Init_FreeType(&library) == 0) {
        m_library = library;
    } else {
        m_error = "FT_Init_FreeType failed";
    }
}

HarfBuzzShaper::~HarfBuzzShaper()
{
    clearFaces();
    if (m_library) {
        FT_Done_FreeType(m_library);
    }
}

void HarfBuzzShaper::setCustomFontFile(const std::string &fontId, const std::string &path)
{
    if (berryreader::core::isCustomFontId(fontId) && !path.empty()) {
        m_customFiles[fontId] = path;
    }
}

std::vector<std::string> HarfBuzzShaper::fallbackFiles(const std::string &fontId) const
{
    return fallbackFilesFor(fontId, false, false);
}

std::vector<std::string> HarfBuzzShaper::fallbackFilesFor(const std::string &fontId,
                                                          bool bold, bool italic) const
{
    std::vector<std::string> ids(1, fontId);
    ids.insert(ids.end(), kFallbackIds, kFallbackIds + sizeof(kFallbackIds) / sizeof(kFallbackIds[0]));
    std::vector<std::string> files;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::string file;
        std::map<std::string, std::string>::const_iterator custom = m_customFiles.find(ids[i]);
        if (custom != m_customFiles.end()) {
            file = custom->second;
        } else if (const berryreader::core::BuiltInFont *font = berryreader::core::findBuiltInFont(ids[i])) {
            const char *faceName = (bold && italic) ? font->boldItalic
                                 : bold ? font->bold
                                 : italic ? font->italic
                                 : font->regular;
            file = m_fontsFolder + "/" + font->folder + "/" + faceName;
        }
        bool seen = file.empty();
        for (std::size_t j = 0; !seen && j < files.size(); ++j) {
            seen = files[j] == file;
        }
        if (!seen) {
            files.push_back(file);
        }
    }
    const std::size_t scripts = sizeof(kScriptFallbackFiles) / sizeof(kScriptFallbackFiles[0]);
    for (std::size_t i = 0; i < scripts; ++i) {
        files.push_back(m_fontsFolder + "/" + kScriptFallbackFiles[i]);
    }
    return files;
}

void HarfBuzzShaper::clearFaces()
{
    for (std::map<std::string, Face>::iterator it = m_faces.begin(); it != m_faces.end(); ++it) {
        // hb_ft_font_create_referenced took its own reference on the face; drop both.
        hb_font_destroy(it->second.font);
        FT_Done_Face(it->second.face);
    }
    m_faces.clear();
}

HarfBuzzShaper::Face *HarfBuzzShaper::faceFor(const std::string &path, int pixelSize)
{
    std::map<std::string, Face>::iterator it = m_faces.find(path);
    if (it == m_faces.end()) {
        if (!m_library) {
            return 0;
        }
        if (m_faces.size() >= kMaxCachedFaces) {
            clearFaces();
        }
        FT_Face face = 0;
        if (FT_New_Face(m_library, path.c_str(), 0, &face) != 0) {
            m_error = "cannot open font file " + path;
            return 0;
        }
        if (FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(pixelSize)) != 0) {
            FT_Done_Face(face);
            m_error = "cannot size font file " + path;
            return 0;
        }
        Face entry;
        entry.face = face;
        entry.font = hb_ft_font_create_referenced(face);
        entry.pixelSize = pixelSize;
        it = m_faces.insert(std::make_pair(path, entry)).first;
    } else if (it->second.pixelSize != pixelSize) {
        if (FT_Set_Pixel_Sizes(it->second.face, 0, static_cast<FT_UInt>(pixelSize)) != 0) {
            m_error = "cannot size font file " + path;
            return 0;
        }
        // The hb_font copies the FreeType scale; tell it the face changed.
        hb_ft_font_changed(it->second.font);
        it->second.pixelSize = pixelSize;
    }
    return &it->second;
}

bool HarfBuzzShaper::shapeWith(Face *face, const std::string &utf8, const ScriptRun &run,
                               const ShapeRequest &request, std::vector<ShapedGlyph> *glyphs)
{
    hb_buffer_t *buffer = hb_buffer_create();
    if (!hb_buffer_allocation_successful(buffer)) {
        hb_buffer_destroy(buffer);
        return false;
    }
    // The whole paragraph is the context (Arabic joining, marks at run edges); only the run
    // is shaped. Clusters are byte offsets into utf8.
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()),
                       static_cast<unsigned int>(run.start), static_cast<int>(run.length));
    hb_buffer_set_direction(buffer, run.direction() == berryreader::core::kRightToLeft
                                        ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    if (run.script != 0) {
        hb_buffer_set_script(buffer, hb_script_from_iso15924_tag(static_cast<hb_tag_t>(run.script)));
    }
    if (!request.language.empty()) {
        hb_buffer_set_language(buffer, hb_language_from_string(request.language.c_str(), -1));
    }
    hb_buffer_guess_segment_properties(buffer);
    hb_shape(face->font, buffer, 0, 0);
    unsigned int count = 0;
    const hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(buffer, &count);
    glyphs->resize(count);
    for (unsigned int i = 0; i < count; ++i) {
        ShapedGlyph &g = (*glyphs)[i];
        g.glyphId = infos[i].codepoint;
        g.cluster = infos[i].cluster;
        g.xAdvance = positions[i].x_advance;
        g.yAdvance = positions[i].y_advance;
        g.xOffset = positions[i].x_offset;
        g.yOffset = positions[i].y_offset;
    }
    hb_buffer_destroy(buffer);
    return true;
}

bool HarfBuzzShaper::shape(const std::string &utf8, const ScriptRun &run,
                           const ShapeRequest &request, ShapedRun *out)
{
    out->glyphs.clear();
    out->source = run;
    out->fontIndex = 0;
    m_error.clear();
    if (run.start > utf8.size() || run.length > utf8.size() - run.start ||
        utf8.size() > kMaxShapedRunBytes) {
        m_error = "run out of range or text too long";
        return false;
    }
    if (request.pixelSize < 1 || request.pixelSize > kMaxPixelSize) {
        m_error = "pixel size outside 1..512";
        return false;
    }
    const std::vector<std::string> files = fallbackFilesFor(request.fontId, request.bold, request.italic);
    bool shapedAny = false;
    std::size_t bestMissing = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        Face *face = faceFor(files[i], request.pixelSize);
        std::vector<ShapedGlyph> glyphs;
        if (!face || !shapeWith(face, utf8, run, request, &glyphs)) {
            continue;
        }
        const std::size_t missing = missingGlyphs(glyphs);
        if (!shapedAny || missing < bestMissing) {
            out->glyphs.swap(glyphs);
            out->fontIndex = static_cast<int>(i);
            bestMissing = missing;
            shapedAny = true;
        }
        if (bestMissing == 0) {
            break;
        }
    }
    if (!shapedAny) {
        if (m_error.empty()) {
            m_error = "no font of the fallback chain could be used";
        }
        return false;
    }
    // A font of the chain that failed to open before the one used must not leave its error.
    m_error.clear();
    return true;
}

bool HarfBuzzShaper::rasterizeGlyph(const std::string &fontId, int fontIndex, int pixelSize,
                                    bool bold, bool italic, unsigned long glyphId,
                                    RasterizedGlyph *out)
{
    if (!out || pixelSize < 1 || pixelSize > kMaxPixelSize) {
        return false;
    }
    out->width = 0;
    out->height = 0;
    out->left = 0;
    out->top = 0;
    out->mask.clear();

    const std::vector<std::string> files = fallbackFilesFor(fontId, bold, italic);
    if (fontIndex < 0 || static_cast<std::size_t>(fontIndex) >= files.size()) {
        return false;
    }
    Face *face = faceFor(files[static_cast<std::size_t>(fontIndex)], pixelSize);
    if (!face) {
        return false;
    }
    if (FT_Load_Glyph(face->face, static_cast<FT_UInt>(glyphId), FT_LOAD_DEFAULT) != 0) {
        return false;
    }
    if (FT_Render_Glyph(face->face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
        return false;
    }
    const FT_GlyphSlot slot = face->face->glyph;
    const FT_Bitmap &bm = slot->bitmap;
    const int w = static_cast<int>(bm.width);
    const int h = static_cast<int>(bm.rows);
    out->width = w;
    out->height = h;
    out->left = slot->bitmap_left;
    out->top = slot->bitmap_top;
    if (w <= 0 || h <= 0 || !bm.buffer) {
        return true;
    }
    out->mask.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    const int pitch = bm.pitch < 0 ? -bm.pitch : bm.pitch;
    for (int row = 0; row < h; ++row) {
        const unsigned char *src = bm.pitch >= 0
            ? (bm.buffer + row * pitch)
            : (bm.buffer + (h - 1 - row) * pitch);
        unsigned char *dst = &out->mask[static_cast<std::size_t>(row) * static_cast<std::size_t>(w)];
        if (bm.pixel_mode == FT_PIXEL_MODE_MONO) {
            for (int col = 0; col < w; ++col) {
                const unsigned char byte = src[col >> 3];
                dst[col] = (byte & (0x80U >> (col & 7))) ? 255 : 0;
            }
        } else {
            for (int col = 0; col < w; ++col) {
                dst[col] = src[col];
            }
        }
    }
    return true;
}

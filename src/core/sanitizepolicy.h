#ifndef BERRYREADER_CORE_SANITIZEPOLICY_H
#define BERRYREADER_CORE_SANITIZEPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The whitelist rules for untrusted chapter markup. The BBIF
// builder's HTML walk (libxml2, src/platform/bbifhtmlwalk.cpp) only feeds elements and attributes
// into these functions; every decision about what may stay is here, so host tests cover it.

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {

/**
 * Version of the derived `content/` format, stored in `books.content_format_version`. Raise it
 * whenever the sanitiser, the file layout or the CSS filter changes in a way that makes old
 * output stale; "Rebuild content" and a future upgrade use it to find stale books.
 * History: 1 = initial; 2 = internal links point to `chapters/NNNN.html#frag` (or `#frag` in the
 * same chapter) instead of the package path, and escaped schemes are refused.
 * TXT output did not change, but shares the number.
 */
const int kContentFormatVersion = 2;

/** Bounds on untrusted chapter data (a book cannot make the sanitiser allocate without limit). */
const std::size_t kMaxChapterSourceBytes = 8 * 1024 * 1024;   ///< [GUESS] larger chapters are skipped.
const std::size_t kMaxChapterOutputBytes = 16 * 1024 * 1024;  ///< Output beyond this is cut.
const int kMaxElementDepth = 200;                             ///< Deeper content is dropped.
const std::size_t kMaxAttributesPerElement = 16;
const std::size_t kMaxAttributeValueBytes = 4096;             ///< Longer values are ignored.
const std::size_t kMaxStylesheetBytes = 512 * 1024;           ///< Source CSS read per file or `<style>`.
const std::size_t kMaxStyleAttributeBytes = 2048;
const int kMaxStylesheetLinksPerChapter = 8;
const int kMaxImagesPerBook = 2000;
const int kMaxStylesheetsPerBook = 200;
const std::size_t kMaxIdBytes = 100;
const std::size_t kMaxTitleAttributeBytes = 300;

/** Longest edge of an image kept in `content/`; bigger ones are downscaled [GUESS: 2048 px]. */
const int kMaxContentImageEdge = 2048;
/** Largest source image decoded, in pixels [GUESS: 16 MP; tune on the device]. */
const long kMaxContentImagePixels = 16L * 1000L * 1000L;

/** What happens to an element. */
enum TagAction {
    kTagKeep,    ///< The element stays (with its filtered attributes).
    kTagUnwrap,  ///< The tag goes, its children stay.
    kTagDrop     ///< The tag and everything inside it go.
};

/**
 * The action for an element name (HTML or XHTML, any case). Unknown names are unwrapped;
 * scripts, styles, frames, objects, media, SVG, MathML, form controls, `link`, `meta`,
 * `base` and similar are dropped with their content (`style` and `link` are read separately
 * by the caller, the BBIF HTML walk).
 */
TagAction tagAction(const std::string &name);

/** True for elements without an end tag that the writer emits (`br`, `hr`, `img`, `wbr`, `col`). */
bool isVoidTag(const std::string &name);

/** How the value of an allowed attribute is checked and cleaned. */
enum AttributeKind {
    kAttrDrop,     ///< Not whitelisted (event handlers, `style` aside, `srcset`, `xlink:href`...).
    kAttrId,       ///< `id` (and `name` on `a`): safe identifier characters only.
    kAttrClass,    ///< `class`: safe tokens only.
    kAttrLang,     ///< `lang` and `xml:lang`.
    kAttrDir,      ///< `dir`: ltr, rtl or auto.
    kAttrTitle,    ///< `title`: cleaned text.
    kAttrStyle,    ///< `style`: run through the CSS filter.
    kAttrHref,     ///< `a href`: resolved to a package path or a fragment, else dropped.
    kAttrSrc,      ///< `img src`: resolved to a stored image, else the element is dropped.
    kAttrAlt,      ///< `img alt`: cleaned text.
    kAttrLength,   ///< `img width` and `height`: digits, or digits and '%'.
    kAttrSpan,     ///< `colspan`, `rowspan`, `span`: a number from 1 to 100.
    kAttrCount,    ///< `ol start`, `li value`: up to four digits.
    kAttrAlign     ///< `align`: left, right, center or justify.
};

/** Kind of an attribute of element `tag` (both lower case; callers lower-case names first). */
AttributeKind attributeKind(const std::string &tag, const std::string &attr);

/**
 * Cleans one attribute value of the given kind (not kAttrHref, kAttrSrc or kAttrStyle, which
 * need more context).
 * @return the value to emit, or "" when it must be dropped
 */
std::string cleanAttributeValue(AttributeKind kind, const std::string &value);

/** `id` text: 1 to kMaxIdBytes characters of letters, digits, '_', '-', '.', ':'. Others are refused. */
bool isSafeIdentifier(const std::string &text);

/** The class tokens of `raw` that are safe identifiers, joined by one space (at most 20). */
std::string cleanClassList(const std::string &raw);

/** Text for element content: control characters (except tab, LF, CR) removed, then escaped (& < >). */
std::string escapeText(const std::string &raw);

/** Text for a double-quoted attribute value: control characters removed, then & < > " escaped. */
std::string escapeAttribute(const std::string &raw);

/**
 * The size an image must be stored at. Nothing is upscaled: when both edges are at most
 * `maxEdge` the size stays and false is returned; otherwise the image is scaled so the longer
 * edge is `maxEdge`, keeping the ratio (each edge at least 1), and true is returned.
 */
bool fitWithin(int width, int height, int maxEdge, int *outWidth, int *outHeight);

/** Relative path inside `content/` of a chapter: "chapters/0007.html" for spine index 7. */
std::string chapterFileName(std::size_t spineIndex);
/** Relative path of a stored image: "images/i0003.jpg"; `extension` is "jpg", "png" or "gif". */
std::string imageFileName(std::size_t index, const std::string &extension);
/** Relative path of a filtered stylesheet: "css/s0002.css". */
std::string stylesheetFileName(std::size_t index);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_EPUBENCRYPTION_H
#define BERRYREADER_CORE_EPUBENCRYPTION_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {

/** Path of the OCF encryption file inside an EPUB (case-sensitive, as in OCF). */
extern const char *const kEpubEncryptionPath;

/** IDPF font obfuscation algorithm (OCF). */
extern const char *const kIdpfFontObfuscation;
/** Adobe font obfuscation algorithm. */
extern const char *const kAdobeFontObfuscation;

/** Largest encryption.xml the scanner accepts; a larger one is treated as malformed. */
const std::size_t kMaxEncryptionXmlBytes = 1024 * 1024;

/** What META-INF/encryption.xml says about a book. */
enum EncryptionVerdict {
    kEncryptionNone,      ///< The file lists no encrypted resource.
    kEncryptionFontsOnly, ///< Only font obfuscation: the book is readable, accept it.
    kEncryptionDrm,       ///< Any other algorithm or an encrypted key: DRM, reject.
    kEncryptionMalformed  ///< Not understood (bad markup, DOCTYPE, NUL bytes, too big): reject.
};

/** True when `algorithm` is one of the two font obfuscation URIs (exact match). */
bool isFontObfuscationAlgorithm(const std::string &algorithm);

/**
 * Decides from META-INF/encryption.xml whether an EPUB is DRM-protected, reading the file
 * in chunks so it is never held in memory as a whole. Element names are matched by local
 * name (namespace prefixes are ignored).
 *
 * The rule fails closed: every `EncryptionMethod` must name a font obfuscation algorithm,
 * every `EncryptedData` must contain one, and any `EncryptedKey` means DRM (font
 * obfuscation never uses keys). Markup the scanner does not understand (a DOCTYPE, which
 * could define entities; NUL bytes, as in UTF-16; a tag longer than 8 KB; an unclosed tag;
 * no `encryption` root element) is kEncryptionMalformed, which callers reject as well.
 * Attribute values are compared as written, so an encoded or unusual spelling of a font
 * algorithm is treated as DRM rather than guessed.
 */
class EncryptionScanner
{
public:
    EncryptionScanner();

    /** Feeds the next bytes of the file. Returns false once the verdict is decided as bad. */
    bool feed(const char *data, std::size_t size);

    /** The verdict after the last feed(). */
    EncryptionVerdict finish() const;

private:
    void consume(char c);
    void endMarkup();
    void handleTag(const std::string &tag);

    enum MarkupKind { kText, kTag, kComment, kCData, kProcessing };

    MarkupKind m_kind;
    std::string m_markup;
    char m_quote;
    std::size_t m_bytes;
    bool m_sawRoot;
    bool m_insideData;
    bool m_dataHasMethod;
    int m_fonts;
    bool m_drm;
    bool m_malformed;
};

/** Convenience for whole documents (tests): feeds `xml` in one call and returns the verdict. */
EncryptionVerdict classifyEncryptionXml(const std::string &xml);

} // namespace core
} // namespace berryreader

#endif

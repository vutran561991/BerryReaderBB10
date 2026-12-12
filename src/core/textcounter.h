#ifndef BERRYREADER_CORE_TEXTCOUNTER_H
#define BERRYREADER_CORE_TEXTCOUNTER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {

/**
 * Streaming estimate of the number of text characters in an (X)HTML chapter, fed with the
 * raw bytes in chunks so a chapter is never held in memory.
 *
 * It is a lenient scanner, not an XML parser, because real chapters are often not
 * well-formed: tags, comments and the content of `<script>`, `<style>` and `<title>` (not
 * reading text) are skipped, an
 * entity ("&amp;", "&#233;") counts as one character, a run of white space counts as one
 * space, and white space at the start or end is not counted. Characters are UTF-8 code
 * points. A chapter in UTF-16 (byte order mark) is not supported and counts 0. The number
 * is an estimate from the raw markup; the sanitised content may refine it.
 */
class TextCounter
{
public:
    TextCounter();

    /** Reads the next chunk. */
    void add(const char *data, std::size_t size);

    /** Characters counted so far (0 when the encoding is not supported). */
    unsigned long count() const;

    /** False once a UTF-16 byte order mark was seen. */
    bool supported() const;

private:
    enum State {
        kText,
        kEntity,
        kTagOpen,      ///< After '<': reading the tag name.
        kTag,          ///< Inside a tag, up to '>' (quotes respected).
        kComment,      ///< Inside "<!-- ... -->".
        kRaw,          ///< Content of script or style.
        kRawLt,        ///< '<' inside raw content.
        kRawClose      ///< "</" inside raw content: reading the name.
    };

    void feed(unsigned char byte);
    /** One state transition; true when `byte` must be processed again in the new state. */
    bool step(unsigned char byte);
    void endTag();
    void countCharacter(unsigned char byte);

    State m_state;
    unsigned long m_count;
    unsigned long m_position;     ///< Bytes seen so far (byte order mark detection).
    unsigned char m_first;
    int m_skip;                   ///< Bytes of a UTF-8 byte order mark still to skip.
    bool m_supported;
    bool m_hasText;               ///< A character was counted already.
    bool m_pendingSpace;
    int m_entityLength;
    std::string m_name;           ///< Tag name being read (lower case, bounded).
    bool m_closing;               ///< The tag being read is a closing tag.
    bool m_lastSlash;             ///< The last byte inside the tag was '/'.
    char m_quote;                 ///< Open attribute quote inside a tag, or 0.
    std::string m_rawName;        ///< "script", "style" or "title" while in raw content.
    std::string m_closeName;
    char m_dash1;                 ///< Last two bytes seen in a comment.
    char m_dash2;
};

} // namespace core
} // namespace berryreader

#endif

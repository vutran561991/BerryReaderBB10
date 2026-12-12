#include "epubencryption.h"

namespace berryreader {
namespace core {

const char *const kEpubEncryptionPath = "META-INF/encryption.xml";
const char *const kIdpfFontObfuscation = "http://www.idpf.org/2008/embedding";
const char *const kAdobeFontObfuscation = "http://ns.adobe.com/pdf/enc#RC";

namespace {

/** Longest single piece of markup (tag, comment, CDATA) the scanner keeps. */
const std::size_t kMaxMarkupBytes = 8 * 1024;

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool endsWith(const std::string &text, const char *suffix, std::size_t length)
{
    return text.size() >= length && text.compare(text.size() - length, length, suffix) == 0;
}

/** The part of a qualified name after the last ':'. */
std::string localName(const std::string &name)
{
    const std::string::size_type colon = name.rfind(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

/** Position of the first byte after the element name in a start or end tag. */
std::string::size_type nameEnd(const std::string &tag, std::string::size_type start)
{
    std::string::size_type i = start;
    while (i < tag.size() && !isSpace(tag[i]) && tag[i] != '/' && tag[i] != '>') {
        ++i;
    }
    return i;
}

/**
 * Finds attribute `wanted` in a start tag. Returns the number of times it occurs (0, 1,
 * or more: a duplicate makes the document malformed) and stores the first value. Returns
 * -1 when the attribute syntax is broken.
 */
int findAttribute(const std::string &tag, std::string::size_type from, const std::string &wanted,
                  std::string *value)
{
    int found = 0;
    std::string::size_type i = from;
    for (;;) {
        while (i < tag.size() && isSpace(tag[i])) {
            ++i;
        }
        if (i >= tag.size() || tag[i] == '/' || tag[i] == '>') {
            return found;
        }
        const std::string::size_type nameStart = i;
        while (i < tag.size() && tag[i] != '=' && !isSpace(tag[i]) && tag[i] != '/' &&
               tag[i] != '>') {
            ++i;
        }
        const std::string name = tag.substr(nameStart, i - nameStart);
        while (i < tag.size() && isSpace(tag[i])) {
            ++i;
        }
        if (i >= tag.size() || tag[i] != '=') {
            return -1;
        }
        ++i;
        while (i < tag.size() && isSpace(tag[i])) {
            ++i;
        }
        if (i >= tag.size() || (tag[i] != '"' && tag[i] != '\'')) {
            return -1;
        }
        const char quote = tag[i++];
        const std::string::size_type close = tag.find(quote, i);
        if (close == std::string::npos) {
            return -1;
        }
        if (name == wanted) {
            if (found == 0) {
                *value = tag.substr(i, close - i);
            }
            ++found;
        }
        i = close + 1;
    }
}

} // namespace

bool isFontObfuscationAlgorithm(const std::string &algorithm)
{
    return algorithm == kIdpfFontObfuscation || algorithm == kAdobeFontObfuscation;
}

EncryptionScanner::EncryptionScanner()
    : m_kind(kText)
    , m_quote(0)
    , m_bytes(0)
    , m_sawRoot(false)
    , m_insideData(false)
    , m_dataHasMethod(false)
    , m_fonts(0)
    , m_drm(false)
    , m_malformed(false)
{
}

bool EncryptionScanner::feed(const char *data, std::size_t size)
{
    m_bytes += size;
    if (m_bytes > kMaxEncryptionXmlBytes) {
        m_malformed = true;
    }
    for (std::size_t i = 0; i < size && !m_malformed && !m_drm; ++i) {
        consume(data[i]);
    }
    return !m_malformed && !m_drm;
}

EncryptionVerdict EncryptionScanner::finish() const
{
    if (m_drm) {
        return kEncryptionDrm;
    }
    if (m_malformed || m_kind != kText || m_insideData || !m_sawRoot) {
        return kEncryptionMalformed;
    }
    return m_fonts > 0 ? kEncryptionFontsOnly : kEncryptionNone;
}

void EncryptionScanner::consume(char c)
{
    if (c == '\0') {
        m_malformed = true;
        return;
    }
    if (m_kind == kText) {
        if (c == '<') {
            m_kind = kTag;
            m_markup = "<";
            m_quote = 0;
        }
        return;
    }
    m_markup += c;
    if (m_markup.size() > kMaxMarkupBytes) {
        m_malformed = true;
        return;
    }
    switch (m_kind) {
    case kComment:
        if (c == '>' && m_markup.size() >= 7 && endsWith(m_markup, "-->", 3)) {
            endMarkup();
        }
        return;
    case kCData:
        if (c == '>' && m_markup.size() >= 12 && endsWith(m_markup, "]]>", 3)) {
            endMarkup();
        }
        return;
    case kProcessing:
        if (c == '>' && m_markup.size() >= 4 && endsWith(m_markup, "?>", 2)) {
            endMarkup();
        }
        return;
    case kTag:
        break;
    case kText:
        return;
    }
    // Comments, CDATA and processing instructions are recognised by their prefix, before
    // any quote could be mistaken for an attribute quote.
    if (m_markup == "<!--") {
        m_kind = kComment;
    } else if (m_markup == "<![CDATA[") {
        m_kind = kCData;
    } else if (m_markup == "<?") {
        m_kind = kProcessing;
    } else if (m_quote != 0) {
        if (c == m_quote) {
            m_quote = 0;
        }
    } else if (c == '"' || c == '\'') {
        m_quote = c;
    } else if (c == '>') {
        handleTag(m_markup);
        endMarkup();
    }
}

void EncryptionScanner::endMarkup()
{
    m_kind = kText;
    m_markup.clear();
    m_quote = 0;
}

void EncryptionScanner::handleTag(const std::string &tag)
{
    // A DOCTYPE (or any other declaration) could define entities: not understood.
    if (tag.size() < 3 || tag[1] == '!') {
        m_malformed = true;
        return;
    }
    const bool endTag = tag[1] == '/';
    const std::string::size_type start = endTag ? 2 : 1;
    const std::string::size_type end = nameEnd(tag, start);
    const std::string name = localName(tag.substr(start, end - start));
    if (name.empty()) {
        m_malformed = true;
        return;
    }
    if (endTag) {
        if (name == "EncryptedData") {
            if (!m_insideData) {
                m_malformed = true;
                return;
            }
            if (!m_dataHasMethod) {
                m_drm = true;
            }
            m_insideData = false;
        }
        return;
    }
    const bool selfClosing = tag[tag.size() - 2] == '/';
    if (!m_sawRoot) {
        m_sawRoot = true;
        if (name != "encryption") {
            m_malformed = true;
        }
        return;
    }
    if (name == "EncryptedKey") {
        m_drm = true;
    } else if (name == "EncryptedData") {
        if (m_insideData) {
            m_malformed = true;
        } else if (selfClosing) {
            m_drm = true;  // No method at all: not font obfuscation.
        } else {
            m_insideData = true;
            m_dataHasMethod = false;
        }
    } else if (name == "EncryptionMethod") {
        std::string algorithm;
        const int count = findAttribute(tag, end, "Algorithm", &algorithm);
        if (count < 0 || count > 1) {
            m_malformed = true;
        } else if (count == 0 || !isFontObfuscationAlgorithm(algorithm)) {
            m_drm = true;
        } else {
            ++m_fonts;
            if (m_insideData) {
                m_dataHasMethod = true;
            }
        }
    }
}

EncryptionVerdict classifyEncryptionXml(const std::string &xml)
{
    EncryptionScanner scanner;
    scanner.feed(xml.data(), xml.size());
    return scanner.finish();
}

} // namespace core
} // namespace berryreader

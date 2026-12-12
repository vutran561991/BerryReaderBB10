#include "textcounter.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kMaxNameBytes = 16;

bool isSpace(unsigned char b)
{
    return b == ' ' || b == '\t' || b == '\r' || b == '\n';
}

bool isAlpha(unsigned char b)
{
    return (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z');
}

bool isAlnum(unsigned char b)
{
    return isAlpha(b) || (b >= '0' && b <= '9');
}

char lower(unsigned char b)
{
    return static_cast<char>((b >= 'A' && b <= 'Z') ? b + ('a' - 'A') : b);
}

/** Characters that can be part of a tag name, including the "!--" that opens a comment. */
bool isNameByte(unsigned char b)
{
    return isAlnum(b) || b == '!' || b == '-' || b == '?' || b == ':';
}

} // namespace

TextCounter::TextCounter()
    : m_state(kText)
    , m_count(0)
    , m_position(0)
    , m_first(0)
    , m_skip(0)
    , m_supported(true)
    , m_hasText(false)
    , m_pendingSpace(false)
    , m_entityLength(0)
    , m_closing(false)
    , m_lastSlash(false)
    , m_quote(0)
    , m_dash1(0)
    , m_dash2(0)
{
}

void TextCounter::add(const char *data, std::size_t size)
{
    for (std::size_t i = 0; i < size && m_supported; ++i) {
        feed(static_cast<unsigned char>(data[i]));
    }
}

unsigned long TextCounter::count() const
{
    return m_supported ? m_count : 0;
}

bool TextCounter::supported() const
{
    return m_supported;
}

void TextCounter::feed(unsigned char byte)
{
    if (m_skip > 0) {
        --m_skip;
        ++m_position;
        return;
    }
    if (m_position == 0) {
        m_first = byte;
        if (byte == 0xEF) {
            // UTF-8 byte order mark (EF BB BF): not text.
            m_skip = 2;
            ++m_position;
            return;
        }
    } else if (m_position == 1 &&
               ((m_first == 0xFF && byte == 0xFE) || (m_first == 0xFE && byte == 0xFF))) {
        m_supported = false;
        return;
    }
    ++m_position;
    while (step(byte)) {
    }
}

void TextCounter::countCharacter(unsigned char byte)
{
    if ((byte & 0xC0) == 0x80) {
        return; // continuation byte of a character already counted
    }
    if (m_pendingSpace && m_hasText) {
        ++m_count;
    }
    m_pendingSpace = false;
    ++m_count;
    m_hasText = true;
}

void TextCounter::endTag()
{
    m_state = kText;
    if (!m_closing && !m_lastSlash && (m_name == "script" || m_name == "style" || m_name == "title")) {
        m_rawName = m_name;
        m_state = kRaw;
    }
}

bool TextCounter::step(unsigned char byte)
{
    switch (m_state) {
    case kEntity:
        ++m_entityLength;
        if (byte == ';') {
            m_state = kText;
            return false;
        }
        if ((isAlnum(byte) || byte == '#') && m_entityLength <= 10) {
            return false;
        }
        m_state = kText; // not an entity after all: the byte is ordinary text
        return true;

    case kText:
        if (byte == '<') {
            m_state = kTagOpen;
            m_name.clear();
            m_closing = false;
            m_lastSlash = false;
            m_quote = 0;
        } else if (byte == '&') {
            countCharacter(byte);
            m_state = kEntity;
            m_entityLength = 0;
        } else if (isSpace(byte)) {
            m_pendingSpace = true;
        } else {
            countCharacter(byte);
        }
        return false;

    case kTagOpen:
        if (m_name.empty() && !m_closing) {
            if (byte == '/') {
                m_closing = true;
                return false;
            }
            if (!isAlpha(byte) && byte != '!' && byte != '?') {
                // A '<' that opens nothing ("a < b"): ordinary text.
                countCharacter('<');
                m_state = kText;
                return true;
            }
        }
        if (isNameByte(byte)) {
            if (m_name.size() < kMaxNameBytes) {
                m_name.push_back(lower(byte));
            }
            if (m_name == "!--") {
                m_state = kComment;
                m_dash1 = 0;
                m_dash2 = 0;
            }
            return false;
        }
        m_state = kTag;
        return true;

    case kTag:
        if (m_quote != 0) {
            if (byte == static_cast<unsigned char>(m_quote)) {
                m_quote = 0;
            }
            m_lastSlash = false;
        } else if (byte == '"' || byte == '\'') {
            m_quote = static_cast<char>(byte);
            m_lastSlash = false;
        } else if (byte == '>') {
            endTag();
        } else {
            m_lastSlash = (byte == '/');
        }
        return false;

    case kComment:
        if (byte == '>' && m_dash1 == '-' && m_dash2 == '-') {
            m_state = kText;
        } else {
            m_dash1 = m_dash2;
            m_dash2 = static_cast<char>(byte);
        }
        return false;

    case kRaw:
        if (byte == '<') {
            m_state = kRawLt;
        }
        return false;

    case kRawLt:
        if (byte == '/') {
            m_state = kRawClose;
            m_closeName.clear();
            return false;
        }
        m_state = kRaw;
        return byte == '<';

    case kRawClose:
        if (isAlnum(byte)) {
            if (m_closeName.size() < kMaxNameBytes) {
                m_closeName.push_back(lower(byte));
            }
            return false;
        }
        if (m_closeName == m_rawName) {
            m_state = kTag;
            m_name = m_rawName;
            m_closing = true;
            m_lastSlash = false;
            m_quote = 0;
        } else {
            m_state = kRaw;
        }
        return true;
    }
    return false;
}

} // namespace core
} // namespace berryreader

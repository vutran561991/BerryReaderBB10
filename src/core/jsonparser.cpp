// The JSON parser behind core::parseJson (declared in jsonvalue.h).
#include "jsonvalue.h"

namespace berryreader {
namespace core {

namespace {

/** Number of continuation bytes after a UTF-8 lead byte, or -1 for a byte that cannot start a character. */
int continuationCount(unsigned char lead)
{
    if (lead < 0x80) {
        return 0;
    }
    if (lead >= 0xC2 && lead <= 0xDF) {
        return 1;
    }
    if (lead >= 0xE0 && lead <= 0xEF) {
        return 2;
    }
    if (lead >= 0xF0 && lead <= 0xF4) {
        return 3;
    }
    return -1;
}

void appendUtf8(unsigned long code, std::string *out)
{
    if (code < 0x80) {
        out->push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out->push_back(static_cast<char>(0xC0 | (code >> 6)));
        out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out->push_back(static_cast<char>(0xE0 | (code >> 12)));
        out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out->push_back(static_cast<char>(0xF0 | (code >> 18)));
        out->push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

const unsigned long kReplacement = 0xFFFD;

} // namespace

/**
 * Recursive-descent parser over one input string. Recursion depth is bounded by
 * JsonLimits::maxDepth, so hostile nesting cannot exhaust the stack.
 */
class JsonParser
{
public:
    JsonParser(const std::string &text, const JsonLimits &limits)
        : m_text(text)
        , m_limits(limits)
        , m_pos(0)
        , m_values(0)
        , m_error(kJsonOk)
    {
    }

    JsonError run(JsonValue *out)
    {
        if (m_text.size() > m_limits.maxBytes) {
            return kJsonTooLarge;
        }
        JsonValue root;
        skipSpace();
        if (!parseValue(&root, 0)) {
            return m_error;
        }
        skipSpace();
        if (m_pos != m_text.size()) {
            return kJsonSyntax;
        }
        *out = root;
        return kJsonOk;
    }

private:
    bool fail(JsonError error)
    {
        if (m_error == kJsonOk) {
            m_error = error;
        }
        return false;
    }

    bool atEnd() const { return m_pos >= m_text.size(); }
    char peek() const { return atEnd() ? '\0' : m_text[m_pos]; }

    void skipSpace()
    {
        while (!atEnd()) {
            const char c = m_text[m_pos];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                return;
            }
            ++m_pos;
        }
    }

    bool literal(const char *word)
    {
        for (std::size_t i = 0; word[i] != '\0'; ++i) {
            if (m_pos + i >= m_text.size() || m_text[m_pos + i] != word[i]) {
                return fail(kJsonSyntax);
            }
        }
        while (*word != '\0') {
            ++word;
            ++m_pos;
        }
        return true;
    }

    bool parseValue(JsonValue *value, int depth)
    {
        if (++m_values > m_limits.maxValues) {
            return fail(kJsonTooManyValues);
        }
        switch (peek()) {
        case '{':
            return parseObject(value, depth + 1);
        case '[':
            return parseArray(value, depth + 1);
        case '"':
            value->m_type = JsonValue::kString;
            return parseString(&value->m_text);
        case 't':
            value->m_type = JsonValue::kBool;
            value->m_bool = true;
            return literal("true");
        case 'f':
            value->m_type = JsonValue::kBool;
            value->m_bool = false;
            return literal("false");
        case 'n':
            value->m_type = JsonValue::kNull;
            return literal("null");
        default:
            return parseNumber(value);
        }
    }

    bool parseArray(JsonValue *value, int depth)
    {
        if (depth > m_limits.maxDepth) {
            return fail(kJsonTooDeep);
        }
        value->m_type = JsonValue::kArray;
        ++m_pos;   // '['
        skipSpace();
        if (peek() == ']') {
            ++m_pos;
            return true;
        }
        for (;;) {
            // Parsed in place: no copy of a subtree.
            value->m_items.push_back(JsonValue());
            if (!parseValue(&value->m_items.back(), depth)) {
                return false;
            }
            skipSpace();
            if (peek() == ',') {
                ++m_pos;
                skipSpace();
                continue;
            }
            if (peek() == ']') {
                ++m_pos;
                return true;
            }
            return fail(kJsonSyntax);
        }
    }

    bool parseObject(JsonValue *value, int depth)
    {
        if (depth > m_limits.maxDepth) {
            return fail(kJsonTooDeep);
        }
        value->m_type = JsonValue::kObject;
        ++m_pos;   // '{'
        skipSpace();
        if (peek() == '}') {
            ++m_pos;
            return true;
        }
        for (;;) {
            if (peek() != '"') {
                return fail(kJsonSyntax);
            }
            value->m_keys.push_back(std::string());
            if (!parseString(&value->m_keys.back())) {
                return false;
            }
            skipSpace();
            if (peek() != ':') {
                return fail(kJsonSyntax);
            }
            ++m_pos;
            skipSpace();
            value->m_items.push_back(JsonValue());
            if (!parseValue(&value->m_items.back(), depth)) {
                return false;
            }
            skipSpace();
            if (peek() == ',') {
                ++m_pos;
                skipSpace();
                continue;
            }
            if (peek() == '}') {
                ++m_pos;
                return true;
            }
            return fail(kJsonSyntax);
        }
    }

    bool hex4(unsigned long *code)
    {
        if (m_pos + 4 > m_text.size()) {
            return fail(kJsonSyntax);
        }
        unsigned long v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') {
                v |= static_cast<unsigned long>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                v |= static_cast<unsigned long>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                v |= static_cast<unsigned long>(c - 'A' + 10);
            } else {
                return fail(kJsonSyntax);
            }
        }
        *code = v;
        return true;
    }

    bool parseEscape(std::string *out)
    {
        if (atEnd()) {
            return fail(kJsonSyntax);
        }
        const char c = m_text[m_pos++];
        switch (c) {
        case '"': out->push_back('"'); return true;
        case '\\': out->push_back('\\'); return true;
        case '/': out->push_back('/'); return true;
        case 'b': out->push_back('\b'); return true;
        case 'f': out->push_back('\f'); return true;
        case 'n': out->push_back('\n'); return true;
        case 'r': out->push_back('\r'); return true;
        case 't': out->push_back('\t'); return true;
        case 'u':
            break;
        default:
            return fail(kJsonSyntax);
        }
        unsigned long code = 0;
        if (!hex4(&code)) {
            return false;
        }
        if (code >= 0xD800 && code <= 0xDBFF) {
            // A high surrogate counts only with a low surrogate escape right after it.
            if (m_pos + 6 <= m_text.size() && m_text[m_pos] == '\\' && m_text[m_pos + 1] == 'u') {
                const std::size_t mark = m_pos;
                m_pos += 2;
                unsigned long low = 0;
                if (!hex4(&low)) {
                    return false;
                }
                if (low >= 0xDC00 && low <= 0xDFFF) {
                    appendUtf8(0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00), out);
                    return true;
                }
                m_pos = mark;   // not a pair: the second escape is read on its own
            }
            appendUtf8(kReplacement, out);
            return true;
        }
        if ((code >= 0xDC00 && code <= 0xDFFF) || code == 0) {
            appendUtf8(kReplacement, out);
            return true;
        }
        appendUtf8(code, out);
        return true;
    }

    bool parseString(std::string *out)
    {
        ++m_pos;   // opening quote
        for (;;) {
            if (atEnd()) {
                return fail(kJsonSyntax);
            }
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos]);
            if (c == '"') {
                ++m_pos;
                return true;
            }
            if (c == '\\') {
                ++m_pos;
                if (!parseEscape(out)) {
                    return false;
                }
                continue;
            }
            if (c < 0x20) {
                return fail(kJsonBadText);
            }
            const int more = continuationCount(c);
            if (more < 0 || m_pos + static_cast<std::size_t>(more) >= m_text.size()) {
                return fail(more < 0 ? kJsonBadText : kJsonSyntax);
            }
            for (int i = 1; i <= more; ++i) {
                const unsigned char next = static_cast<unsigned char>(m_text[m_pos + i]);
                if ((next & 0xC0) != 0x80) {
                    return fail(kJsonBadText);
                }
            }
            // Overlong three-byte forms, UTF-16 surrogates and code points above U+10FFFF.
            if (more >= 2) {
                const unsigned char second = static_cast<unsigned char>(m_text[m_pos + 1]);
                if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second >= 0xA0) ||
                    (c == 0xF0 && second < 0x90) || (c == 0xF4 && second >= 0x90)) {
                    return fail(kJsonBadText);
                }
            }
            out->append(m_text, m_pos, static_cast<std::size_t>(more) + 1);
            m_pos += static_cast<std::size_t>(more) + 1;
        }
    }

    bool digits()
    {
        const std::size_t start = m_pos;
        while (!atEnd() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') {
            ++m_pos;
        }
        return m_pos > start;
    }

    bool parseNumber(JsonValue *value)
    {
        const std::size_t start = m_pos;
        if (peek() == '-') {
            ++m_pos;
        }
        if (peek() == '0') {
            ++m_pos;
        } else if (!digits()) {
            return fail(kJsonSyntax);
        }
        if (peek() == '.') {
            ++m_pos;
            if (!digits()) {
                return fail(kJsonSyntax);
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++m_pos;
            if (peek() == '+' || peek() == '-') {
                ++m_pos;
            }
            if (!digits()) {
                return fail(kJsonSyntax);
            }
        }
        value->m_type = JsonValue::kNumber;
        value->m_text.assign(m_text, start, m_pos - start);
        return true;
    }

    const std::string &m_text;
    const JsonLimits &m_limits;
    std::size_t m_pos;
    std::size_t m_values;
    JsonError m_error;
};

JsonError parseJson(const std::string &text, const JsonLimits &limits, JsonValue *out)
{
    JsonParser parser(text, limits);
    return parser.run(out);
}

} // namespace core
} // namespace berryreader

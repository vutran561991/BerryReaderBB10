#include "jsonvalue.h"

namespace berryreader {
namespace core {

namespace {

const JsonValue &nullValue()
{
    static const JsonValue value;
    return value;
}

const std::string &emptyText()
{
    static const std::string text;
    return text;
}

} // namespace

const char *jsonErrorName(JsonError error)
{
    switch (error) {
    case kJsonOk:
        return "ok";
    case kJsonTooLarge:
        return "too_large";
    case kJsonTooDeep:
        return "too_deep";
    case kJsonTooManyValues:
        return "too_many_values";
    case kJsonSyntax:
        return "syntax";
    case kJsonBadText:
        return "bad_text";
    }
    return "unknown";
}

JsonValue::JsonValue()
    : m_type(kNull)
    , m_bool(false)
{
}

JsonValue::Type JsonValue::type() const { return m_type; }
bool JsonValue::isNull() const { return m_type == kNull; }
bool JsonValue::isString() const { return m_type == kString; }
bool JsonValue::isNumber() const { return m_type == kNumber; }
bool JsonValue::isArray() const { return m_type == kArray; }
bool JsonValue::isObject() const { return m_type == kObject; }

bool JsonValue::boolean() const
{
    return m_type == kBool && m_bool;
}

const std::string &JsonValue::text() const
{
    return (m_type == kString || m_type == kNumber) ? m_text : emptyText();
}

bool JsonValue::toInteger(long long *out) const
{
    if (m_type != kNumber || m_text.empty()) {
        return false;
    }
    std::size_t i = 0;
    const bool negative = m_text[0] == '-';
    if (negative) {
        i = 1;
    }
    if (i >= m_text.size()) {
        return false;
    }
    // 18 digits always fit in a signed 64-bit value; longer integers are refused.
    if (m_text.size() - i > 18) {
        return false;
    }
    long long v = 0;
    for (; i < m_text.size(); ++i) {
        const char c = m_text[i];
        if (c < '0' || c > '9') {
            return false;
        }
        v = v * 10 + (c - '0');
    }
    *out = negative ? -v : v;
    return true;
}

std::size_t JsonValue::size() const
{
    return (m_type == kArray || m_type == kObject) ? m_items.size() : 0;
}

const JsonValue &JsonValue::at(std::size_t index) const
{
    return index < size() ? m_items[index] : nullValue();
}

const std::string &JsonValue::keyAt(std::size_t index) const
{
    return (m_type == kObject && index < m_keys.size()) ? m_keys[index] : emptyText();
}

const JsonValue *JsonValue::member(const std::string &key) const
{
    if (m_type != kObject) {
        return 0;
    }
    for (std::size_t i = 0; i < m_keys.size(); ++i) {
        if (m_keys[i] == key) {
            return &m_items[i];
        }
    }
    return 0;
}

std::string JsonValue::stringMember(const std::string &key) const
{
    const JsonValue *value = member(key);
    return value && value->isString() ? value->m_text : std::string();
}

} // namespace core
} // namespace berryreader

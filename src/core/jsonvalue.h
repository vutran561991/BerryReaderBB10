#ifndef BERRYREADER_CORE_JSONVALUE_H
#define BERRYREADER_CORE_JSONVALUE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/**
 * Bounds for parseJson. Every response from the network is untrusted, so the parser
 * refuses input that is larger, deeper or has more values than these, instead of using memory
 * or stack in proportion to what a server sends.
 */
struct JsonLimits {
    std::size_t maxBytes;    ///< Input size.
    int maxDepth;            ///< Nesting of arrays and objects (the parser recurses once per level).
    std::size_t maxValues;   ///< Values of any kind, keys not counted.

    JsonLimits() : maxBytes(512 * 1024), maxDepth(24), maxValues(50000) {}
};

/** Why parseJson refused its input. */
enum JsonError {
    kJsonOk,
    kJsonTooLarge,       ///< More than maxBytes.
    kJsonTooDeep,        ///< Nested deeper than maxDepth.
    kJsonTooManyValues,  ///< More than maxValues.
    kJsonSyntax,         ///< Not JSON (RFC 8259), including trailing text.
    kJsonBadText         ///< A string is not valid UTF-8, or holds a raw control character.
};

/** Stable English name of an error, e.g. "too_deep". */
const char *jsonErrorName(JsonError error);

/**
 * One parsed JSON value: null, a boolean, a number (kept as its text), a UTF-8 string, an array
 * or an object (members in document order; a repeated key is kept, member() finds the first).
 * Plain value type; the tree is bounded by the JsonLimits of the parse that made it.
 */
class JsonValue
{
public:
    enum Type { kNull, kBool, kNumber, kString, kArray, kObject };

    JsonValue();

    Type type() const;
    bool isNull() const;
    bool isString() const;
    bool isNumber() const;
    bool isArray() const;
    bool isObject() const;

    /** The boolean (false for any other type). */
    bool boolean() const;
    /** The UTF-8 text of a string, or the literal text of a number; empty for other types. */
    const std::string &text() const;
    /**
     * A number that is a plain integer ("12", "-3"; no fraction or exponent) and fits in a
     * long long. Returns false for anything else, without touching `out`.
     */
    bool toInteger(long long *out) const;

    /** Number of elements of an array or members of an object; 0 otherwise. */
    std::size_t size() const;
    /** Element `index` of an array (or the value of member `index` of an object). Must be < size(). */
    const JsonValue &at(std::size_t index) const;
    /** Key of member `index` of an object (empty for an array). Must be < size(). */
    const std::string &keyAt(std::size_t index) const;
    /** The first member called `key` of an object, or null (0) when there is none or this is not an object. */
    const JsonValue *member(const std::string &key) const;
    /** Text of the string member `key`, or "" when it is missing or not a string. */
    std::string stringMember(const std::string &key) const;

private:
    friend class JsonParser;

    Type m_type;
    bool m_bool;
    std::string m_text;
    std::vector<JsonValue> m_items;
    std::vector<std::string> m_keys;   ///< Objects only: one key per item.
};

/**
 * Parses `text` as one JSON document (RFC 8259: white space around one value, nothing after
 * it) within `limits`. Strings must be valid UTF-8 without raw control characters; `\u`
 * escapes are decoded to UTF-8 (a surrogate pair to one character; a lone surrogate and
 * `\u0000` become U+FFFD). `out` is only set on kJsonOk.
 */
JsonError parseJson(const std::string &text, const JsonLimits &limits, JsonValue *out);

} // namespace core
} // namespace berryreader

#endif

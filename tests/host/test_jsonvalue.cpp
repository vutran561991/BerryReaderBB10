#include "doctest.h"

#include <string>

#include "core/jsonvalue.h"

using namespace berryreader::core;

namespace {

JsonError parse(const std::string &text, JsonValue *out)
{
    return parseJson(text, JsonLimits(), out);
}

JsonError parseWith(const std::string &text, std::size_t maxBytes, int maxDepth,
                    std::size_t maxValues)
{
    JsonLimits limits;
    limits.maxBytes = maxBytes;
    limits.maxDepth = maxDepth;
    limits.maxValues = maxValues;
    JsonValue value;
    return parseJson(text, limits, &value);
}

} // namespace

TEST_CASE("json: scalars, arrays and objects")
{
    JsonValue v;
    REQUIRE(parse(" {\"a\": [1, -2, 3.5e2, true, false, null], \"b\": \"x\", \"c\": {}} ", &v) == kJsonOk);
    REQUIRE(v.isObject());
    CHECK(v.size() == 3);
    CHECK(v.keyAt(0) == "a");
    const JsonValue *a = v.member("a");
    REQUIRE(a != 0);
    REQUIRE(a->isArray());
    CHECK(a->size() == 6);
    long long n = 0;
    CHECK(a->at(0).toInteger(&n));
    CHECK(n == 1);
    CHECK(a->at(1).toInteger(&n));
    CHECK(n == -2);
    CHECK_FALSE(a->at(2).toInteger(&n));   // fraction/exponent
    CHECK(a->at(2).text() == "3.5e2");
    CHECK(a->at(3).boolean());
    CHECK_FALSE(a->at(4).boolean());
    CHECK(a->at(5).isNull());
    CHECK(a->at(99).isNull());             // out of range: a null value
    CHECK(v.stringMember("b") == "x");
    CHECK(v.stringMember("a").empty());     // not a string
    CHECK(v.stringMember("missing").empty());
    CHECK(v.member("c")->isObject());
    CHECK(v.member("c")->size() == 0);
    CHECK(a->member("x") == 0);             // not an object
    CHECK(a->keyAt(0).empty());
    CHECK(a->text().empty());
    CHECK(v.type() == JsonValue::kObject);
    CHECK_FALSE(v.isString());
    CHECK_FALSE(v.isNumber());
}

TEST_CASE("json: empty containers, top-level scalars and a repeated key")
{
    JsonValue v;
    REQUIRE(parse("[]", &v) == kJsonOk);
    CHECK(v.isArray());
    CHECK(v.size() == 0);
    REQUIRE(parse("\"text\"", &v) == kJsonOk);
    CHECK(v.isString());
    CHECK(v.text() == "text");
    CHECK(v.size() == 0);
    REQUIRE(parse("0", &v) == kJsonOk);
    CHECK(v.isNumber());
    REQUIRE(parse("{\"k\": 1, \"k\": 2}", &v) == kJsonOk);
    long long n = 0;
    REQUIRE(v.member("k")->toInteger(&n));
    CHECK(n == 1);   // the first one wins
}

TEST_CASE("json: integers that do not fit are refused, not wrapped")
{
    JsonValue v;
    long long n = 7;
    REQUIRE(parse("123456789012345678", &v) == kJsonOk);
    CHECK(v.toInteger(&n));
    CHECK(n == 123456789012345678LL);
    REQUIRE(parse("1234567890123456789", &v) == kJsonOk);
    n = 7;
    CHECK_FALSE(v.toInteger(&n));
    CHECK(n == 7);
    REQUIRE(parse("-", &v) == kJsonSyntax);
    REQUIRE(parse("true", &v) == kJsonOk);
    CHECK_FALSE(v.toInteger(&n));
}

TEST_CASE("json: escapes and UTF-8")
{
    JsonValue v;
    REQUIRE(parse("\"a\\\"b\\\\c\\/d\\b\\f\\n\\r\\t\"", &v) == kJsonOk);
    CHECK(v.text() == "a\"b\\c/d\b\f\n\r\t");
    REQUIRE(parse("\"\\u0041\\u00e9\\u1ec7\"", &v) == kJsonOk);
    CHECK(v.text() == "A\xc3\xa9\xe1\xbb\x87");
    REQUIRE(parse("\"\\ud83d\\ude00\"", &v) == kJsonOk);   // surrogate pair
    CHECK(v.text() == "\xf0\x9f\x98\x80");
    REQUIRE(parse("\"Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t\"", &v) == kJsonOk);
    CHECK(v.text() == "Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t");
}

TEST_CASE("json: lone surrogates and NUL become U+FFFD")
{
    JsonValue v;
    const std::string replacement = "\xef\xbf\xbd";
    REQUIRE(parse("\"\\ud800x\"", &v) == kJsonOk);
    CHECK(v.text() == replacement + "x");
    REQUIRE(parse("\"\\udc00\"", &v) == kJsonOk);
    CHECK(v.text() == replacement);
    REQUIRE(parse("\"\\ud800\\u0041\"", &v) == kJsonOk);   // high surrogate, then not a low one
    CHECK(v.text() == replacement + "A");
    REQUIRE(parse("\"\\u0000\"", &v) == kJsonOk);
    CHECK(v.text() == replacement);
    CHECK(parse("\"\\ud800\\uZZZZ\"", &v) == kJsonSyntax);
}

TEST_CASE("json: bad text is refused")
{
    JsonValue v;
    CHECK(parse("\"a\nb\"", &v) == kJsonBadText);          // raw control character
    CHECK(parse("\"\xff\"", &v) == kJsonBadText);          // not a UTF-8 lead byte
    CHECK(parse("\"\xc3(\"", &v) == kJsonBadText);         // bad continuation
    CHECK(parse("\"\xe0\x80\x80\"", &v) == kJsonBadText);  // overlong
    CHECK(parse("\"\xed\xa0\x80\"", &v) == kJsonBadText);  // UTF-16 surrogate
    CHECK(parse("\"\xf4\x90\x80\x80\"", &v) == kJsonBadText);  // above U+10FFFF
    CHECK(parse("\"\xf0\x80\x80\x80\"", &v) == kJsonBadText);  // overlong four bytes
    CHECK(parse("\"\xc3", &v) == kJsonSyntax);             // cut inside a character
}

TEST_CASE("json: syntax errors")
{
    JsonValue v;
    const char *bad[] = {
        "", "   ", "{", "[1,]", "[1 2]", "{\"a\" 1}", "{\"a\":}", "{a:1}", "{\"a\":1,}",
        "tru", "nul", "fals", "01", "1.", ".5", "1e", "-x", "\"abc", "\"\\x\"", "\"\\u12\"",
        "[1] [2]", "{} x", "+1", "NaN", "\"\\", "{\"a\":1 \"b\":2}"
    };
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CAPTURE(bad[i]);
        CHECK(parse(bad[i], &v) == kJsonSyntax);
    }
}

TEST_CASE("json: limits")
{
    CHECK(parseWith("[1,2,3]", 6, 24, 100) == kJsonTooLarge);
    CHECK(parseWith("[1,2,3]", 7, 24, 100) == kJsonOk);
    CHECK(parseWith("[[[1]]]", 100, 3, 100) == kJsonOk);
    CHECK(parseWith("[[[[1]]]]", 100, 3, 100) == kJsonTooDeep);
    CHECK(parseWith("{\"a\":{\"b\":{\"c\":{}}}}", 100, 3, 100) == kJsonTooDeep);
    CHECK(parseWith("[1,2,3]", 100, 24, 4) == kJsonOk);
    CHECK(parseWith("[1,2,3]", 100, 24, 3) == kJsonTooManyValues);
    // Hostile nesting far beyond the default limit fails fast instead of recursing.
    JsonValue v;
    CHECK(parse(std::string(100000, '['), &v) == kJsonTooDeep);
    std::string many = "[";
    for (int i = 0; i < 60000; ++i) {
        many += "0,";
    }
    many += "0]";
    CHECK(parse(many, &v) == kJsonTooManyValues);
    CHECK(parse(std::string(600 * 1024, ' '), &v) == kJsonTooLarge);
}

TEST_CASE("json: the output is untouched on failure, and error names are stable")
{
    JsonValue v;
    REQUIRE(parse("[1]", &v) == kJsonOk);
    REQUIRE(parse("[1,", &v) == kJsonSyntax);
    CHECK(v.isArray());
    CHECK(v.size() == 1);
    CHECK(std::string(jsonErrorName(kJsonOk)) == "ok");
    CHECK(std::string(jsonErrorName(kJsonTooLarge)) == "too_large");
    CHECK(std::string(jsonErrorName(kJsonTooDeep)) == "too_deep");
    CHECK(std::string(jsonErrorName(kJsonTooManyValues)) == "too_many_values");
    CHECK(std::string(jsonErrorName(kJsonSyntax)) == "syntax");
    CHECK(std::string(jsonErrorName(kJsonBadText)) == "bad_text");
    CHECK(std::string(jsonErrorName(static_cast<JsonError>(99))) == "unknown");
}

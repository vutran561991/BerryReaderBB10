#include "doctest.h"

#include <string>

#include "core/textencoding.h"

using namespace berryreader::core;

namespace {

/** Converts `bytes` in one chunk. */
std::string decode(TextEncoding encoding, const std::string &bytes, std::size_t *replaced = 0)
{
    TextDecoder decoder(encoding);
    std::string out;
    decoder.add(bytes.data(), bytes.size(), &out);
    decoder.finish(&out);
    if (replaced) {
        *replaced = decoder.replacements();
    }
    return out;
}

/** Converts `bytes` one byte at a time (every character is split between chunks). */
std::string decodeByByte(TextEncoding encoding, const std::string &bytes)
{
    TextDecoder decoder(encoding);
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        decoder.add(bytes.data() + i, 1, &out);
    }
    decoder.finish(&out);
    return out;
}

EncodingDetection detect(const std::string &bytes, TextEncoding fallback = kEncodingWindows1252,
                         std::size_t chunk = 0)
{
    EncodingDetector detector(fallback);
    if (chunk == 0) {
        detector.add(bytes.data(), bytes.size());
    } else {
        for (std::size_t i = 0; i < bytes.size(); i += chunk) {
            const std::size_t n = bytes.size() - i < chunk ? bytes.size() - i : chunk;
            detector.add(bytes.data() + i, n);
        }
    }
    return detector.finish();
}

const std::string kReplacement = "\xEF\xBF\xBD";

} // namespace

TEST_CASE("encoding names round trip and are case-insensitive")
{
    const TextEncoding all[] = { kEncodingUtf8, kEncodingUtf16Le, kEncodingUtf16Be,
                                 kEncodingWindows1252, kEncodingWindows1258 };
    for (std::size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        TextEncoding parsed = kEncodingUtf8;
        CHECK(textEncodingFromName(textEncodingName(all[i]), &parsed));
        CHECK(parsed == all[i]);
    }
    TextEncoding parsed = kEncodingUtf8;
    CHECK(textEncodingFromName("Windows-1258", &parsed));
    CHECK(parsed == kEncodingWindows1258);
    CHECK_FALSE(textEncodingFromName("latin1", &parsed));
    CHECK_FALSE(textEncodingFromName("utf-8x", &parsed));
    CHECK_FALSE(textEncodingFromName("utf-", &parsed));
    CHECK_FALSE(textEncodingFromName("", &parsed));
    CHECK(std::string(textEncodingName(static_cast<TextEncoding>(99))) == "unknown");
}

TEST_CASE("only the Windows encodings are single-byte")
{
    CHECK(isSingleByteEncoding(kEncodingWindows1252));
    CHECK(isSingleByteEncoding(kEncodingWindows1258));
    CHECK_FALSE(isSingleByteEncoding(kEncodingUtf8));
    CHECK_FALSE(isSingleByteEncoding(kEncodingUtf16Le));
    CHECK_FALSE(isSingleByteEncoding(kEncodingUtf16Be));
}

TEST_CASE("UTF-8 passes through, also when split between chunks")
{
    const std::string viet = "Vi\xE1\xBB\x87t Nam \xF0\x9F\x98\x80 \xC4\x91";
    CHECK(decode(kEncodingUtf8, viet) == viet);
    CHECK(decodeByByte(kEncodingUtf8, viet) == viet);
}

TEST_CASE("a UTF-8 byte order mark is dropped, a later U+FEFF is kept")
{
    CHECK(decode(kEncodingUtf8, "\xEF\xBB\xBF" "ab") == "ab");
    CHECK(decode(kEncodingUtf8, "a\xEF\xBB\xBF" "b") == "a\xEF\xBB\xBF" "b");
    CHECK(decodeByByte(kEncodingUtf8, "\xEF\xBB\xBF" "ab") == "ab");
}

TEST_CASE("invalid UTF-8 becomes U+FFFD and is counted")
{
    std::size_t replaced = 0;
    CHECK(decode(kEncodingUtf8, "a\x80" "b", &replaced) == "a" + kReplacement + "b");
    CHECK(replaced == 1);
    CHECK(decode(kEncodingUtf8, "\xC0\xAF", &replaced) == kReplacement + kReplacement);   // overlong
    CHECK(decode(kEncodingUtf8, "\xC3" "a", &replaced) == kReplacement + "a");            // cut short
    CHECK(decode(kEncodingUtf8, "\xE1\xBB", &replaced) == kReplacement);                  // cut at the end
    CHECK(replaced == 1);
    CHECK(decode(kEncodingUtf8, "\xED\xA0\x80", &replaced) == kReplacement);              // surrogate
    CHECK(decode(kEncodingUtf8, "\xF4\x90\x80\x80", &replaced) == kReplacement);          // > U+10FFFF
    CHECK(decode(kEncodingUtf8, "\xF5", &replaced) == kReplacement);
    CHECK(decode(kEncodingUtf8, "\xE0\x80\x80", &replaced) == kReplacement);              // overlong 3 bytes
}

TEST_CASE("UTF-16 little and big endian, with surrogate pairs")
{
    // "A", "Việt" (U+1EC7), U+1F600 as a surrogate pair
    const std::string le("\xFF\xFE" "A\0\xC7\x1E\x3D\xD8\x00\xDE", 10);
    const std::string be("\xFE\xFF\0" "A\x1E\xC7\xD8\x3D\xDE\x00", 10);
    const std::string expected = "A\xE1\xBB\x87\xF0\x9F\x98\x80";
    CHECK(decode(kEncodingUtf16Le, le) == expected);
    CHECK(decode(kEncodingUtf16Be, be) == expected);
    CHECK(decodeByByte(kEncodingUtf16Le, le) == expected);
    CHECK(decodeByByte(kEncodingUtf16Be, be) == expected);
}

TEST_CASE("broken UTF-16 becomes U+FFFD")
{
    std::size_t replaced = 0;
    // lone high surrogate followed by an ordinary unit
    CHECK(decode(kEncodingUtf16Le, std::string("\x3D\xD8" "a\0", 4), &replaced) == kReplacement + "a");
    CHECK(replaced == 1);
    // lone low surrogate
    CHECK(decode(kEncodingUtf16Le, std::string("\x00\xDE", 2)) == kReplacement);
    // high surrogate at the end of the text
    CHECK(decode(kEncodingUtf16Le, std::string("\x3D\xD8", 2)) == kReplacement);
    // two high surrogates, then a pair
    CHECK(decode(kEncodingUtf16Le, std::string("\x3D\xD8\x3D\xD8\x00\xDE", 6), &replaced) ==
          kReplacement + "\xF0\x9F\x98\x80");
    // an odd trailing byte
    CHECK(decode(kEncodingUtf16Le, std::string("a\0b", 3)) == "a" + kReplacement);
}

TEST_CASE("Windows-1252 maps the high bytes")
{
    CHECK(decode(kEncodingWindows1252, "caf\xE9") == "caf\xC3\xA9");
    CHECK(decode(kEncodingWindows1252, "\x80") == "\xE2\x82\xAC");          // euro
    CHECK(decode(kEncodingWindows1252, "\x93hi\x94") == "\xE2\x80\x9C" "hi\xE2\x80\x9D");
    CHECK(decode(kEncodingWindows1252, "\x8E") == "\xC5\xBD");              // Z with caron
    std::size_t replaced = 0;
    CHECK(decode(kEncodingWindows1252, "\x81", &replaced) == kReplacement);  // no character
    CHECK(replaced == 1);
}

TEST_CASE("Windows-1258 maps Vietnamese letters and tone marks")
{
    CHECK(decode(kEncodingWindows1258, "\xC3\xE3") == "\xC4\x82\xC4\x83");   // Ă ă
    CHECK(decode(kEncodingWindows1258, "\xD0\xF0") == "\xC4\x90\xC4\x91");   // Đ đ
    CHECK(decode(kEncodingWindows1258, "\xD5\xF5") == "\xC6\xA0\xC6\xA1");   // Ơ ơ
    CHECK(decode(kEncodingWindows1258, "\xDD\xFD") == "\xC6\xAF\xC6\xB0");   // Ư ư
    CHECK(decode(kEncodingWindows1258, "\xFE") == "\xE2\x82\xAB");           // ₫
    // "e" + combining acute (0xEC) and the other combining marks
    CHECK(decode(kEncodingWindows1258, "e\xEC") == "e\xCC\x81");
    CHECK(decode(kEncodingWindows1258, "\xCC\xD2\xDE\xF2") == "\xCC\x80\xCC\x89\xCC\x83\xCC\xA3");
    CHECK(decode(kEncodingWindows1258, "\xE9") == "\xC3\xA9");               // plain Latin-1 letter
    CHECK(decode(kEncodingWindows1258, "\x93") == "\xE2\x80\x9C");
    CHECK(decode(kEncodingWindows1258, "\x8A") == kReplacement);             // undefined in 1258
}

TEST_CASE("a NUL byte is passed through as U+0000 in the single-byte encodings")
{
    CHECK(decode(kEncodingWindows1252, std::string("a\0b", 3)) == std::string("a\0b", 3));
}

TEST_CASE("detection: byte order marks decide")
{
    EncodingDetection d = detect("\xEF\xBB\xBF" "abc");
    CHECK(d.encoding == kEncodingUtf8);
    CHECK(d.fromBom);
    CHECK(d.verdict == kVerdictOk);

    d = detect(std::string("\xFF\xFE" "a\0", 4));
    CHECK(d.encoding == kEncodingUtf16Le);
    CHECK(d.fromBom);
    CHECK(d.verdict == kVerdictOk);   // NUL bytes are normal in UTF-16

    d = detect(std::string("\xFE\xFF\0" "a", 4));
    CHECK(d.encoding == kEncodingUtf16Be);
    CHECK(d.verdict == kVerdictOk);

    // UTF-8 with a mark stays UTF-8 even when it has invalid bytes
    d = detect("\xEF\xBB\xBF" "a\xE9");
    CHECK(d.encoding == kEncodingUtf8);
    CHECK(d.fromBom);
}

TEST_CASE("detection: UTF-32 marks are refused")
{
    CHECK(detect(std::string("\xFF\xFE\0\0a\0\0\0", 8)).verdict == kVerdictUnsupported);
    CHECK(detect(std::string("\0\0\xFE\xFF\0\0\0" "a", 8)).verdict == kVerdictUnsupported);
}

TEST_CASE("detection: valid UTF-8 and ASCII stay UTF-8")
{
    EncodingDetection d = detect("plain ascii\n");
    CHECK(d.encoding == kEncodingUtf8);
    CHECK_FALSE(d.fromBom);
    CHECK(d.verdict == kVerdictOk);
    d = detect("Vi\xE1\xBB\x87t");
    CHECK(d.encoding == kEncodingUtf8);
    CHECK(detect("").encoding == kEncodingUtf8);
}

TEST_CASE("detection: a file that is not UTF-8 uses the fallback")
{
    CHECK(detect("caf\xE9 au lait").encoding == kEncodingWindows1252);
    CHECK(detect("caf\xE9 au lait", kEncodingWindows1258).encoding == kEncodingWindows1258);
    // a fallback that is not single-byte is replaced by the default
    CHECK(detect("caf\xE9", kEncodingUtf16Le).encoding == kDefaultFallbackEncoding);
    // a short file, decided at the end of the stream
    CHECK(detect("\xE9").encoding == kEncodingWindows1252);
    CHECK(detect("ab").encoding == kEncodingUtf8);
}

TEST_CASE("detection: NUL bytes mean a binary file")
{
    CHECK(detect(std::string("text\0more", 9)).verdict == kVerdictBinary);
    CHECK(detect(std::string("\0", 1)).verdict == kVerdictBinary);
    // a UTF-16 file without a mark is also refused (documented limit)
    CHECK(detect(std::string("a\0b\0c\0", 6)).verdict == kVerdictBinary);
}

TEST_CASE("detection gives the same answer however the file is chunked")
{
    const std::string text = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t caf\xE9";   // invalid as UTF-8 (0xE9 alone)
    const std::string utf8 = "\xEF\xBB\xBF" "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t";
    for (std::size_t chunk = 1; chunk <= 5; ++chunk) {
        CHECK(detect(text, kEncodingWindows1258, chunk).encoding == kEncodingWindows1258);
        CHECK(detect(utf8, kEncodingWindows1258, chunk).encoding == kEncodingUtf8);
        CHECK(detect(std::string("\xFF\xFE" "a\0", 4), kEncodingWindows1252, chunk).encoding ==
              kEncodingUtf16Le);
    }
}

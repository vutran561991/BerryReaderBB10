#ifndef BERRYREADER_CORE_TEXTENCODING_H
#define BERRYREADER_CORE_TEXTENCODING_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {

/**
 * Text encodings a TXT book may be stored in. UTF-8 (with or without a byte
 * order mark) and UTF-16 (byte order mark required) are detected; the two single-byte encodings
 * are the fallback for a file that is not valid UTF-8 and has no byte order mark. The user will
 * pick the fallback in a later version; until then the caller passes the default.
 */
enum TextEncoding {
    kEncodingUtf8,
    kEncodingUtf16Le,
    kEncodingUtf16Be,
    kEncodingWindows1252,  ///< Western European; every byte but five maps to a character.
    kEncodingWindows1258   ///< Vietnamese (tone marks as combining characters).
};

/** The encoding used when a file is not valid UTF-8 and the user has not chosen one [GUESS]. */
const TextEncoding kDefaultFallbackEncoding = kEncodingWindows1252;

/** Stable lower-case name for the log and for a future setting: "utf-8", "utf-16le", ... */
const char *textEncodingName(TextEncoding encoding);

/** Parses a name from textEncodingName (case-insensitive). False when it is not one of them. */
bool textEncodingFromName(const std::string &name, TextEncoding *encoding);

/** True for the encodings that may be a fallback (one byte per character). */
bool isSingleByteEncoding(TextEncoding encoding);

/**
 * Streaming converter from a text encoding to UTF-8. Bytes arrive in chunks of any size (a
 * character may be split between two chunks) and nothing is held back but the few bytes of
 * an unfinished character, so the memory used does not depend on the file size.
 *
 * Input that is not valid in the encoding (a stray continuation byte, an unpaired UTF-16
 * surrogate, a byte with no character in the single-byte table, an odd trailing byte) becomes
 * U+FFFD and is counted in replacements(); decoding never stops and never fails. A byte order
 * mark (U+FEFF) at the very start of the text is dropped.
 */
class TextDecoder
{
public:
    explicit TextDecoder(TextEncoding encoding);

    /** Converts the next chunk and appends the UTF-8 text to `out`. */
    void add(const char *data, std::size_t size, std::string *out);

    /** Ends the text: an unfinished character becomes U+FFFD. */
    void finish(std::string *out);

    /** Number of U+FFFD produced because the input was invalid. */
    std::size_t replacements() const;

private:
    void byteUtf8(unsigned char byte, std::string *out);
    void byteUtf16(unsigned char byte, std::string *out);
    void unitUtf16(unsigned long unit, std::string *out);
    void put(unsigned long codePoint, std::string *out);
    void replace(std::string *out);

    TextEncoding m_encoding;
    std::size_t m_replacements;
    bool m_atStart;            ///< Nothing was produced yet (a byte order mark may still come).
    int m_need;                ///< UTF-8: continuation bytes still expected.
    unsigned long m_cp;        ///< UTF-8: code point being assembled.
    unsigned long m_min;       ///< UTF-8: smallest legal value for the sequence (overlong check).
    bool m_haveByte;           ///< UTF-16: the first byte of a code unit was read.
    unsigned char m_firstByte;
    unsigned long m_high;      ///< UTF-16: pending high surrogate, or 0.
};

/** What the detector found. */
enum EncodingVerdict {
    kVerdictOk,           ///< `encoding` is usable.
    kVerdictBinary,       ///< NUL bytes in a stream that is not UTF-16: not a text file.
    kVerdictUnsupported   ///< A byte order mark of an encoding that is not supported (UTF-32).
};

/** Result of EncodingDetector::finish. */
struct EncodingDetection {
    EncodingDetection() : encoding(kEncodingUtf8), fromBom(false), verdict(kVerdictOk) {}

    TextEncoding encoding;
    bool fromBom;           ///< The encoding came from a byte order mark.
    EncodingVerdict verdict;
};

/**
 * Streaming detection of the encoding of a whole text file (a first pass over the file; the
 * caller reads it again to convert). The rules, in order:
 *  1. a byte order mark decides: EF BB BF is UTF-8, FF FE is UTF-16 little endian, FE FF is
 *     UTF-16 big endian; the UTF-32 marks are refused (kVerdictUnsupported);
 *  2. without a mark the whole stream must be valid UTF-8, else `fallback` is used;
 *  3. NUL bytes in anything but UTF-16 mean a binary file (kVerdictBinary). A UTF-16 file
 *     without a byte order mark therefore counts as binary [GUESS: rare; the user's choice of
 *     encoding may come later].
 * An ASCII-only file is UTF-8. `fallback` must be a single-byte encoding (otherwise
 * kDefaultFallbackEncoding is used).
 */
class EncodingDetector
{
public:
    explicit EncodingDetector(TextEncoding fallback);

    /** Reads the next chunk of the file. */
    void add(const char *data, std::size_t size);

    /** Ends the file and gives the verdict. */
    EncodingDetection finish();

private:
    void decide();
    void scan(const char *data, std::size_t size);

    TextEncoding m_fallback;
    unsigned char m_head[4];
    std::size_t m_headSize;
    bool m_decided;
    EncodingDetection m_result;
    TextDecoder m_check;       ///< Validates UTF-8 (its output is discarded).
    std::string m_scratch;
    bool m_validating;         ///< Not UTF-16: validate UTF-8 and look for NUL bytes.
    bool m_sawNul;
};

} // namespace core
} // namespace berryreader

#endif

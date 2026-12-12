#include "icutextanalyzer.h"

#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uscript.h>

using berryreader::core::LineBreak;
using berryreader::core::ScriptRun;
using berryreader::core::TextDirection;

namespace {

/** UTF-8 to ICU UTF-16 plus the unit -> byte map (one extra entry for the end). */
bool toUChars(const std::string &utf8, std::vector<UChar> *chars, std::vector<std::size_t> *map)
{
    if (utf8.size() > kMaxAnalyzedParagraphBytes) {
        return false;
    }
    std::vector<unsigned short> units;
    berryreader::core::utf8ToUtf16(utf8, &units, map);
    chars->assign(units.begin(), units.end());
    return true;
}

/** Code point at UTF-16 index `i` (a surrogate pair is read as one) and its unit count. */
UChar32 codepointAt(const std::vector<UChar> &chars, std::size_t i, std::size_t *units)
{
    const UChar first = chars[i];
    if (first >= 0xD800 && first <= 0xDBFF && i + 1 < chars.size()) {
        const UChar second = chars[i + 1];
        if (second >= 0xDC00 && second <= 0xDFFF) {
            *units = 2;
            return 0x10000 + ((static_cast<UChar32>(first) - 0xD800) << 10) +
                   (static_cast<UChar32>(second) - 0xDC00);
        }
    }
    *units = 1;
    return first;
}

/** ISO 15924 tag of a script code, 0 for Common, Inherited and unknown. */
unsigned long tagOf(UScriptCode script)
{
    if (script == USCRIPT_COMMON || script == USCRIPT_INHERITED || script == USCRIPT_INVALID_CODE) {
        return 0;
    }
    return berryreader::core::scriptTag(uscript_getShortName(script));
}

/**
 * Splits the bidi run [start, limit) (UTF-16 units) by script and appends the pieces.
 * A Common/Inherited character never starts a new piece; the first strong script of a
 * piece that started with Common characters becomes its script.
 */
void appendScriptRuns(const std::vector<UChar> &chars, const std::vector<std::size_t> &map,
                      std::size_t start, std::size_t limit, unsigned char level,
                      std::vector<ScriptRun> *runs)
{
    std::size_t pieceStart = start;
    unsigned long pieceTag = 0;
    std::size_t i = start;
    while (i < limit) {
        std::size_t units = 1;
        const UChar32 cp = codepointAt(chars, i, &units);
        UErrorCode error = U_ZERO_ERROR;
        const unsigned long tag = tagOf(uscript_getScript(cp, &error));
        if (U_SUCCESS(error) && tag != 0) {
            if (pieceTag == 0) {
                pieceTag = tag;
            } else if (tag != pieceTag) {
                runs->push_back(ScriptRun(map[pieceStart], map[i] - map[pieceStart], pieceTag, level));
                pieceStart = i;
                pieceTag = tag;
            }
        }
        i += units;
    }
    runs->push_back(ScriptRun(map[pieceStart], map[limit] - map[pieceStart], pieceTag, level));
}

} // namespace

bool IcuBidiAnalyzer::analyze(const std::string &utf8, TextDirection base,
                              std::vector<ScriptRun> *runs)
{
    runs->clear();
    std::vector<UChar> chars;
    std::vector<std::size_t> map;
    if (!toUChars(utf8, &chars, &map)) {
        return false;
    }
    if (chars.empty()) {
        return true;
    }
    const int32_t length = static_cast<int32_t>(chars.size());
    UErrorCode error = U_ZERO_ERROR;
    UBiDi *bidi = ubidi_openSized(length, 0, &error);
    if (U_SUCCESS(error)) {
        // ICU keeps a pointer to the text: `chars` outlives every use of `bidi` below.
        ubidi_setPara(bidi, &chars[0], length,
                      base == berryreader::core::kRightToLeft ? 1 : 0, 0, &error);
    }
    int32_t position = 0;
    while (U_SUCCESS(error) && position < length) {
        int32_t limit = position;
        UBiDiLevel level = 0;
        ubidi_getLogicalRun(bidi, position, &limit, &level);
        if (limit <= position || limit > length) {
            error = U_INTERNAL_PROGRAM_ERROR;
            break;
        }
        appendScriptRuns(chars, map, static_cast<std::size_t>(position),
                         static_cast<std::size_t>(limit), static_cast<unsigned char>(level), runs);
        position = limit;
    }
    if (bidi) {
        ubidi_close(bidi);
    }
    if (U_FAILURE(error)) {
        runs->clear();
        return false;
    }
    return true;
}

IcuLineBreakAnalyzer::IcuLineBreakAnalyzer()
    : m_iterator(0)
{
}

IcuLineBreakAnalyzer::~IcuLineBreakAnalyzer()
{
    if (m_iterator) {
        ubrk_close(m_iterator);
    }
}

bool IcuLineBreakAnalyzer::findBreaks(const std::string &utf8, std::vector<LineBreak> *breaks)
{
    breaks->clear();
    std::vector<UChar> chars;
    std::vector<std::size_t> map;
    if (!toUChars(utf8, &chars, &map)) {
        return false;
    }
    if (chars.empty()) {
        return true;
    }
    const int32_t length = static_cast<int32_t>(chars.size());
    UErrorCode error = U_ZERO_ERROR;
    if (!m_iterator) {
        m_iterator = ubrk_open(UBRK_LINE, "", &chars[0], length, &error);
    } else {
        ubrk_setText(m_iterator, &chars[0], length, &error);
    }
    if (U_FAILURE(error) || !m_iterator) {
        if (m_iterator) {
            ubrk_close(m_iterator);
            m_iterator = 0;
        }
        return false;
    }
    ubrk_first(m_iterator);
    for (int32_t boundary = ubrk_next(m_iterator); boundary != UBRK_DONE;
         boundary = ubrk_next(m_iterator)) {
        if (boundary <= 0 || boundary > length) {
            continue;
        }
        const int32_t status = ubrk_getRuleStatus(m_iterator);
        const bool mandatory = status >= UBRK_LINE_HARD && status < UBRK_LINE_HARD_LIMIT;
        breaks->push_back(LineBreak(map[static_cast<std::size_t>(boundary)], mandatory));
    }
    // The iterator points at `chars`, which goes out of scope: detach it from the text.
    UErrorCode reset = U_ZERO_ERROR;
    ubrk_setText(m_iterator, 0, 0, &reset);
    if (breaks->empty() || breaks->back().offset != utf8.size()) {
        breaks->push_back(LineBreak(utf8.size(), false));
    }
    return true;
}

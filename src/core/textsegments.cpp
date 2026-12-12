// Cluster boundaries, the bidi visual reorder and script tags of textshaping.h (split out
// of textshaping.cpp to keep both files short). Standard C++03 only.

#include "textshaping.h"

#include <algorithm>

namespace berryreader {
namespace core {

namespace {

bool isContinuation(unsigned char b)
{
    return (b & 0xC0) == 0x80;
}

/** Code point ranges (inclusive, sorted) that extend the previous cluster. */
struct Range {
    unsigned long first;
    unsigned long last;
};

const Range kExtenders[] = {
    { 0x0300, 0x036F }, { 0x0483, 0x0489 },                          // general, Cyrillic
    { 0x0591, 0x05BD }, { 0x05BF, 0x05BF }, { 0x05C1, 0x05C2 },      // Hebrew
    { 0x05C4, 0x05C5 }, { 0x05C7, 0x05C7 },
    { 0x0610, 0x061A }, { 0x064B, 0x065F }, { 0x0670, 0x0670 },      // Arabic
    { 0x06D6, 0x06DC }, { 0x06DF, 0x06E4 }, { 0x06E7, 0x06E8 }, { 0x06EA, 0x06ED },
    { 0x0E31, 0x0E31 }, { 0x0E34, 0x0E3A }, { 0x0E47, 0x0E4E },      // Thai
    { 0x1AB0, 0x1AFF }, { 0x1DC0, 0x1DFF },                          // extended / supplement
    { 0x200C, 0x200D },                                              // ZWNJ, ZWJ
    { 0x20D0, 0x20FF },                                              // marks for symbols
    { 0xFE00, 0xFE0F }, { 0xFE20, 0xFE2F },                          // variation selectors, half marks
    { 0x1F3FB, 0x1F3FF },                                            // emoji skin tones
    { 0xE0100, 0xE01EF }                                             // variation selectors supplement
};

const unsigned long kZeroWidthJoiner = 0x200D;

/** True when `pos` is the first byte of a code point as decodeUtf8 reads it. */
bool isCodepointStart(const std::string &text, std::size_t pos)
{
    if (pos == 0 || pos >= text.size()) {
        return true;
    }
    if (!isContinuation(static_cast<unsigned char>(text[pos]))) {
        return true;
    }
    // Walk back to a possible lead byte; a sequence that decodes past `pos` contains it.
    std::size_t lead = pos;
    while (lead > 0 && pos - lead < 3 && isContinuation(static_cast<unsigned char>(text[lead]))) {
        --lead;
    }
    std::size_t end = lead;
    unsigned long cp = 0;
    decodeUtf8(text, &end, &cp);
    return end <= pos;
}

/** Start of the code point that ends at `pos` (pos > 0 and a code point start). */
std::size_t previousCodepointStart(const std::string &text, std::size_t pos)
{
    for (std::size_t back = 4; back >= 2; --back) {
        if (back > pos) {
            continue;
        }
        const std::size_t start = pos - back;
        std::size_t end = start;
        unsigned long cp = 0;
        decodeUtf8(text, &end, &cp);
        if (end == pos && !isContinuation(static_cast<unsigned char>(text[start]))) {
            return start;
        }
    }
    return pos - 1;
}

unsigned long codepointAt(const std::string &text, std::size_t pos)
{
    unsigned long cp = 0;
    decodeUtf8(text, &pos, &cp);
    return cp;
}

void reverseRange(std::vector<std::size_t> *order, std::size_t first, std::size_t last)
{
    std::reverse(order->begin() + static_cast<std::ptrdiff_t>(first),
                 order->begin() + static_cast<std::ptrdiff_t>(last));
}

} // namespace

bool isClusterExtender(unsigned long cp)
{
    const std::size_t count = sizeof(kExtenders) / sizeof(kExtenders[0]);
    for (std::size_t i = 0; i < count; ++i) {
        if (cp < kExtenders[i].first) {
            return false;
        }
        if (cp <= kExtenders[i].last) {
            return true;
        }
    }
    return false;
}

bool isClusterBoundary(const std::string &text, std::size_t byteOffset)
{
    if (byteOffset == 0 || byteOffset >= text.size()) {
        return true;
    }
    if (!isCodepointStart(text, byteOffset)) {
        return false;
    }
    const unsigned long current = codepointAt(text, byteOffset);
    if (isClusterExtender(current)) {
        return false;
    }
    const unsigned long previous = codepointAt(text, previousCodepointStart(text, byteOffset));
    if (previous == '\r' && current == '\n') {
        return false;
    }
    // A zero width joiner glues the next character (emoji sequences, Indic conjuncts).
    return previous != kZeroWidthJoiner;
}

std::size_t nextClusterBoundary(const std::string &text, std::size_t byteOffset)
{
    std::size_t pos = byteOffset;
    while (pos < text.size()) {
        ++pos;
        if (isClusterBoundary(text, pos)) {
            return pos;
        }
    }
    return text.size();
}

std::size_t previousClusterBoundary(const std::string &text, std::size_t byteOffset)
{
    std::size_t pos = std::min(byteOffset, text.size());
    while (pos > 0) {
        --pos;
        if (isClusterBoundary(text, pos)) {
            return pos;
        }
    }
    return 0;
}

std::size_t clampToClusterBoundary(const std::string &text, std::size_t byteOffset)
{
    if (byteOffset >= text.size()) {
        return text.size();
    }
    return isClusterBoundary(text, byteOffset) ? byteOffset
                                               : previousClusterBoundary(text, byteOffset);
}

void reorderVisual(const std::vector<unsigned char> &levels, std::vector<std::size_t> *visualOrder)
{
    const std::size_t count = levels.size();
    visualOrder->resize(count);
    unsigned int highest = 0;
    unsigned int lowestOdd = kMaxBidiLevel + 1;
    for (std::size_t i = 0; i < count; ++i) {
        (*visualOrder)[i] = i;
        const unsigned int level = std::min<unsigned int>(levels[i], kMaxBidiLevel);
        highest = std::max(highest, level);
        if ((level & 1) && level < lowestOdd) {
            lowestOdd = level;
        }
    }
    // Reverse every maximal sequence at `level` or above, for each level from the highest
    // down to the lowest odd one (UAX #9 L2). The order is permuted in place so the
    // reversals compose.
    for (unsigned int level = highest; level >= lowestOdd && level > 0; --level) {
        std::size_t i = 0;
        while (i < count) {
            if (std::min<unsigned int>(levels[(*visualOrder)[i]], kMaxBidiLevel) < level) {
                ++i;
                continue;
            }
            std::size_t end = i;
            while (end < count &&
                   std::min<unsigned int>(levels[(*visualOrder)[end]], kMaxBidiLevel) >= level) {
                ++end;
            }
            reverseRange(visualOrder, i, end);
            i = end;
        }
    }
}

unsigned long scriptTag(const char *tag)
{
    if (!tag) {
        return 0;
    }
    unsigned long value = 0;
    for (int i = 0; i < 4; ++i) {
        const unsigned char c = static_cast<unsigned char>(tag[i]);
        const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (!letter) {
            return 0;
        }
        value = (value << 8) | c;
    }
    return tag[4] == '\0' ? value : 0;
}

} // namespace core
} // namespace berryreader

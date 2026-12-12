#include "textsearch.h"

#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

const unsigned long kReplacement = 0xFFFD;
const unsigned long kEllipsis = 0x2026;

// Base letters of U+00C0-U+00FF; '?' = no base letter (handled by lowerNoBase).
const char kLatin1[] =
    "aaaaaa?ceeeeiiii"   // C0-CF
    "?nooooo?ouuuuy??"   // D0-DF
    "aaaaaa?ceeeeiiii"   // E0-EF
    "?nooooo?ouuuuy?y";  // F0-FF

// Base letters of U+0100-U+017F (Latin Extended-A), 16 per row.
const char kLatinExtA[] =
    "aaaaaaccccccccdd"   // 0100
    "ddeeeeeeeeeegggg"   // 0110
    "gggghhhhiiiiiiii"   // 0120
    "ii??jjkk?lllllll"   // 0130
    "lllnnnnnn???oooo"   // 0140
    "oo??rrrrrrssssss"   // 0150
    "ssttttttuuuuuuuu"   // 0160
    "uuuuwwyyyzzzzzzs";  // 0170

bool isWhite(unsigned long cp)
{
    return cp == 0x20 || (cp >= 0x09 && cp <= 0x0D) || cp == 0x85 || cp == 0xA0 || cp == 0x1680
        || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 || cp == 0x202F
        || cp == 0x205F || cp == 0x3000;
}

/** Lower case of a letter that has no base letter (ae, eth, thorn, ligatures). */
unsigned long lowerNoBase(unsigned long cp)
{
    if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) {
        return cp + 0x20;
    }
    if (cp == 0x132 || cp == 0x14A || cp == 0x152) {
        return cp + 1;
    }
    return cp;
}

/** Vietnamese, Latin Extended-B and Greek/Cyrillic letters; 0 when `cp` is not one of them. */
unsigned long foldOther(unsigned long cp)
{
    if (cp >= 0x1EA0 && cp <= 0x1EF9) {
        if (cp <= 0x1EB7) return 'a';
        if (cp <= 0x1EC7) return 'e';
        if (cp <= 0x1ECB) return 'i';
        if (cp <= 0x1EE3) return 'o';
        if (cp <= 0x1EF1) return 'u';
        return 'y';
    }
    if (cp == 0x1A0 || cp == 0x1A1) return 'o';
    if (cp == 0x1AF || cp == 0x1B0) return 'u';
    if (cp >= 0x1CD && cp <= 0x1DC) {
        if (cp <= 0x1CE) return 'a';
        if (cp <= 0x1D0) return 'i';
        if (cp <= 0x1D2) return 'o';
        return 'u';
    }
    if (cp >= 0x410 && cp <= 0x42F) return cp + 0x20;
    if (cp >= 0x400 && cp <= 0x40F) return cp + 0x50;
    if (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) return cp + 0x20;
    return 0;
}

/** Appends `text` with the five HTML special characters escaped. */
void appendEscaped(const std::string &text, std::string *out)
{
    for (std::size_t i = 0; i < text.size(); ++i) {
        switch (text[i]) {
        case '&': *out += "&amp;"; break;
        case '<': *out += "&lt;"; break;
        case '>': *out += "&gt;"; break;
        case '"': *out += "&quot;"; break;
        case '\'': *out += "&#39;"; break;
        default: out->push_back(text[i]); break;
        }
    }
}

} // namespace

unsigned long foldCodepoint(unsigned long cp)
{
    if (cp < 0x80) {
        if (cp == 0) {
            return 0;
        }
        if (cp >= 'A' && cp <= 'Z') {
            return cp + 0x20;
        }
        return isWhite(cp) ? 0x20 : cp;
    }
    if (cp >= 0x300 && cp <= 0x36F) {
        return 0;  // combining marks: the base letter before them stays
    }
    if (isWhite(cp)) {
        return 0x20;
    }
    if (cp >= 0xC0 && cp <= 0xFF) {
        const char base = kLatin1[cp - 0xC0];
        return base == '?' ? lowerNoBase(cp) : static_cast<unsigned long>(base);
    }
    if (cp >= 0x100 && cp <= 0x17F) {
        const char base = kLatinExtA[cp - 0x100];
        return base == '?' ? lowerNoBase(cp) : static_cast<unsigned long>(base);
    }
    const unsigned long other = foldOther(cp);
    return other != 0 ? other : cp;
}

void foldText(const std::string &text, FoldedText *out)
{
    out->points.clear();
    out->origin.clear();
    out->points.reserve(text.size());
    out->origin.reserve(text.size());
    std::size_t pos = 0;
    std::size_t index = 0;
    unsigned long cp = 0;
    while (decodeUtf8(text, &pos, &cp)) {
        const unsigned long folded = foldCodepoint(cp);
        if (folded != 0) {
            out->points.push_back(folded);
            out->origin.push_back(index);
        }
        ++index;
    }
    out->originalLength = index;
}

QueryStatus normaliseQuery(const std::string &raw, FoldedText *folded)
{
    folded->points.clear();
    folded->origin.clear();
    folded->originalLength = 0;

    // Find the first and last code point that are not white space, remembering byte offsets.
    std::size_t pos = 0;
    std::size_t firstByte = std::string::npos;
    std::size_t endByte = 0;
    unsigned long cp = 0;
    for (;;) {
        const std::size_t before = pos;
        if (!decodeUtf8(raw, &pos, &cp)) {
            break;
        }
        if (cp == kReplacement) {
            // decodeUtf8 yields U+FFFD for a bad byte; a literal U+FFFD in a query is refused too.
            return kQueryInvalid;
        }
        if (!isWhite(cp)) {
            if (firstByte == std::string::npos) {
                firstByte = before;
            }
            endByte = pos;
        }
    }
    if (firstByte == std::string::npos) {
        return kQueryTooShort;
    }
    const std::string trimmed = raw.substr(firstByte, endByte - firstByte);
    if (trimmed.size() > kMaxQueryBytes) {
        return kQueryTooLong;
    }
    FoldedText result;
    foldText(trimmed, &result);
    if (result.points.size() < kMinQueryCodepoints) {
        return kQueryTooShort;
    }
    *folded = result;
    return kQueryOk;
}

void findAll(const FoldedText &haystack, const FoldedText &needle, std::size_t maxMatches,
             std::vector<TextMatch> *out)
{
    out->clear();
    const std::size_t n = needle.points.size();
    const std::size_t h = haystack.points.size();
    if (n == 0 || maxMatches == 0 || n > h) {
        return;
    }
    std::size_t i = 0;
    while (i + n <= h && out->size() < maxMatches) {
        std::size_t k = 0;
        while (k < n && haystack.points[i + k] == needle.points[k]) {
            ++k;
        }
        if (k < n) {
            ++i;
            continue;
        }
        // The match runs to the next kept letter, so marks after the last letter belong to it.
        const std::size_t start = haystack.origin[i];
        const std::size_t end = (i + n < h) ? haystack.origin[i + n] : haystack.originalLength;
        out->push_back(TextMatch(start, end - start));
        i += n;
    }
}

void findAll(const std::string &blockText, const FoldedText &needle, std::size_t maxMatches,
             std::vector<TextMatch> *out)
{
    FoldedText folded;
    foldText(blockText, &folded);
    findAll(folded, needle, maxMatches, out);
}

Snippet makeSnippet(const std::string &text, std::size_t matchStart, std::size_t matchLength,
                    std::size_t radius)
{
    Snippet snippet;
    if (radius > kMaxSnippetRadius) {
        radius = kMaxSnippetRadius;
    }
    const std::size_t total = codepointCount(text);
    if (matchStart > total) {
        matchStart = total;
    }
    if (matchLength > total - matchStart) {
        matchLength = total - matchStart;
    }
    if (matchLength > kMaxSnippetMatch) {
        matchLength = kMaxSnippetMatch;
    }
    const std::size_t matchEnd = matchStart + matchLength;
    const std::size_t from = matchStart > radius ? matchStart - radius : 0;
    const std::size_t to = (matchEnd + radius < total) ? matchEnd + radius : total;

    std::size_t pos = byteOffsetForCodepoint(text, from);
    bool previousWhite = true;  // drops white space at the start of the window
    unsigned long cp = 0;
    for (std::size_t index = from; index < to && decodeUtf8(text, &pos, &cp); ++index) {
        if (isWhite(cp)) {
            if (previousWhite) {
                continue;
            }
            cp = 0x20;
            previousWhite = true;
        } else {
            previousWhite = false;
        }
        std::string *part = index < matchStart ? &snippet.before
                          : (index < matchEnd ? &snippet.match : &snippet.after);
        appendUtf8(part, cp);
    }
    if (!snippet.after.empty() && snippet.after[snippet.after.size() - 1] == ' ') {
        snippet.after.erase(snippet.after.size() - 1);  // trailing white space of the window
    }
    if (from > 0) {
        std::string cut;
        appendUtf8(&cut, kEllipsis);
        snippet.before = cut + snippet.before;
    }
    if (to < total) {
        appendUtf8(&snippet.after, kEllipsis);
    }
    return snippet;
}

std::string snippetToHtml(const Snippet &snippet)
{
    std::string html;
    appendEscaped(snippet.before, &html);
    html += "<b>";
    appendEscaped(snippet.match, &html);
    html += "</b>";
    appendEscaped(snippet.after, &html);
    return html;
}

} // namespace core
} // namespace berryreader

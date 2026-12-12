#ifndef BERRYREADER_CORE_TEXTSEARCH_H
#define BERRYREADER_CORE_TEXTSEARCH_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Search in book: case-insensitive and diacritic-insensitive matching over
// the UTF-8 text of one block, plus the snippet shown for a hit. The caller streams blocks,
// applies the 100-result cap and builds the HTML; nothing here does I/O. Matches are per block:
// a phrase that spans two blocks is not found.
//
// Folding is one code point to one code point (plus dropped combining marks), so a folded
// position maps back to an original code point index and highlights stay exact.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Shortest query accepted, in code points (after trimming and folding). */
const std::size_t kMinQueryCodepoints = 2;

/** Longest query accepted, in UTF-8 bytes (after trimming). */
const std::size_t kMaxQueryBytes = 200;

/** Most results a search shows (the caller applies it; one more would mean "truncated"). */
const std::size_t kMaxSearchResults = 100;

/** Longest radius and match part of a snippet, in code points; bounds the snippet size. */
const std::size_t kMaxSnippetRadius = 100;
const std::size_t kMaxSnippetMatch = 100;

/** Text folded for matching, with the way back to the original code point indexes. */
struct FoldedText {
    FoldedText() : originalLength(0) {}

    std::vector<unsigned long> points;   ///< Folded code points.
    std::vector<std::size_t> origin;     ///< origin[i] = index of the original code point that points[i] came from.
    std::size_t originalLength;          ///< Code points of the original text.
};

/** One match, in code point indexes of the original (unfolded) text. */
struct TextMatch {
    TextMatch() : start(0), length(0) {}
    TextMatch(std::size_t s, std::size_t l) : start(s), length(l) {}

    std::size_t start;
    std::size_t length;  ///< Includes combining marks that follow the last matched letter.
};

/**
 * Folds one code point: lower case, diacritics removed (precomposed Latin, Latin Extended-A,
 * Vietnamese U+1EA0-U+1EF9, a few Greek and Cyrillic capitals), U+0111 and U+0110 to 'd',
 * any white space to U+0020. Letters with no base letter ('ss', 'ae' ...) keep their lower
 * case form.
 * @return the folded code point, or 0 for a combining mark (U+0300-U+036F), which is dropped
 */
unsigned long foldCodepoint(unsigned long codepoint);

/**
 * Folds UTF-8 text. Invalid UTF-8 never fails: each bad byte becomes U+FFFD.
 * @param text UTF-8 text of any size
 * @param out  receives the folded points and the index map (previous content is replaced)
 */
void foldText(const std::string &text, FoldedText *out);

/** Why a query was refused. */
enum QueryStatus {
    kQueryOk = 0,
    kQueryTooShort,   ///< Fewer than kMinQueryCodepoints code points left after trimming and folding.
    kQueryTooLong,    ///< More than kMaxQueryBytes bytes after trimming.
    kQueryInvalid     ///< Not valid UTF-8.
};

/**
 * Validates and folds a typed query: white space at both ends is trimmed, then the length
 * limits are checked.
 * @param raw    the text the reader typed (UTF-8)
 * @param folded receives the folded query when the result is kQueryOk (otherwise cleared)
 */
QueryStatus normaliseQuery(const std::string &raw, FoldedText *folded);

/**
 * Finds every match of a folded query in a folded text, left to right, without overlap.
 * @param haystack   folded block text
 * @param needle     folded query (empty: nothing is found)
 * @param maxMatches stop after this many (0 means none)
 * @param out        receives the matches (previous content is replaced)
 */
void findAll(const FoldedText &haystack, const FoldedText &needle, std::size_t maxMatches,
             std::vector<TextMatch> *out);

/** Folds `blockText` and finds every match; see the folded overload. */
void findAll(const std::string &blockText, const FoldedText &needle, std::size_t maxMatches,
             std::vector<TextMatch> *out);

/** The text shown for a hit: plain text, the caller escapes it and marks `match`. */
struct Snippet {
    std::string before;  ///< Context before the match; starts with an ellipsis when the text was cut.
    std::string match;   ///< The matched text (as written in the book).
    std::string after;   ///< Context after the match; ends with an ellipsis when the text was cut.
};

/**
 * Cuts the context around a match: `radius` code points on each side, runs of white space
 * collapsed to one space, leading and trailing white space removed, "..." (U+2026) where the
 * text was cut. Bounded: at most (2 * kMaxSnippetRadius + kMaxSnippetMatch) code points plus two
 * ellipses, whatever the input.
 * @param text        the block text (UTF-8)
 * @param matchStart  first code point of the match (clamped to the text)
 * @param matchLength code points of the match (clamped to the text and to kMaxSnippetMatch)
 * @param radius      code points of context on each side (clamped to kMaxSnippetRadius)
 */
Snippet makeSnippet(const std::string &text, std::size_t matchStart, std::size_t matchLength,
                    std::size_t radius);

/**
 * The snippet as HTML for a rich-text label: each part is escaped (& < > " ') and only the
 * `<b>` around the match is added here. Book text is untrusted, so nothing else reaches the
 * markup.
 */
std::string snippetToHtml(const Snippet &snippet);

} // namespace core
} // namespace berryreader

#endif

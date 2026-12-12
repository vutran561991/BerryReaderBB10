#ifndef BERRYREADER_CORE_OPENLIBRARYMAP_H
#define BERRYREADER_CORE_OPENLIBRARYMAP_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>
#include <vector>

#include "jsonvalue.h"
#include "metadatapolicy.h"

namespace berryreader {
namespace core {

/*
 * How an Open Library answer becomes candidates: mapping of the edition and
 * search answers (parsed with parseJson) and ranking. Every text is cleaned and bounded here.
 */

/** Candidates shown for one lookup (search results are asked for this many). */
const std::size_t kMaxLookupCandidates = 10;

/** One book proposed by Open Library; every text is already cleaned and bounded. */
struct MetadataCandidate {
    MetadataCandidate() : coverId(0), editionCount(0), fromIsbn(false), score(0) {}

    std::string key;        ///< "/books/OL…M" (edition) or "/works/OL…W" (work).
    EditableFields fields;  ///< Proposed title, author, ISBN (digits) and language tag; empty = no proposal.
    std::string year;       ///< First publish year or publish date, for display only.
    long long coverId;      ///< 0 when there is no cover.
    int editionCount;
    bool fromIsbn;          ///< Found by the book's own ISBN.
    int score;              ///< Set by rankCandidates.
};

/**
 * A two-letter language tag for a MARC 21 / ISO 639-2 code ("eng" -> "en", "vie" -> "vi",
 * "fre" and "fra" -> "fr"); "" for a code not in the small table (the language is then not proposed).
 */
std::string languageFromMarcCode(const std::string &code);

/**
 * Maps an edition record (the answer of isbnLookupUrl): title, ISBN (isbn_13, else isbn_10,
 * else `requestedIsbn`, each only when valid), the first language, the first positive cover
 * id and the publish date. The record names its authors only by key, so the author stays
 * empty. Returns false when the answer is not an object or has no title.
 */
bool mapEditionRecord(const JsonValue &root, const std::string &requestedIsbn,
                      MetadataCandidate *out);

/**
 * Appends the works of a search answer ("docs") to `out`, at most `maxResults`: title, up to
 * three author names, the year, the cover id and, only when the work lists exactly one
 * language, that language. Documents without a title are skipped. Returns the number added.
 */
std::size_t mapSearchResults(const JsonValue &root, std::size_t maxResults,
                             std::vector<MetadataCandidate> *out);

/**
 * Sorts candidates best first and keeps at most kMaxLookupCandidates, with one entry per key.
 * The score favours the ISBN match, then a title equal to the stored one (ASCII case,
 * punctuation and white space ignored), then a shared author word, then a cover. Equal scores
 * keep their order (the order Open Library returned).
 */
void rankCandidates(const EditableFields &stored, std::vector<MetadataCandidate> *candidates);

} // namespace core
} // namespace berryreader

#endif

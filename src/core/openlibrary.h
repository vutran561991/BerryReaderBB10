#ifndef BERRYREADER_CORE_OPENLIBRARY_H
#define BERRYREADER_CORE_OPENLIBRARY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>
#include <vector>

#include "metadatapolicy.h"
#include "openlibrarymap.h"

namespace berryreader {
namespace core {

/*
 * Open Library lookup rules: which URLs may be requested, which
 * requests a lookup makes (the mapping of the answers is in openlibrarymap.h). Only search metadata (title,
 * author, ISBN) is ever sent; never book content.
 */

/** Hosts a request may go to: HTTPS only, the API and its cover server. */
extern const char *const kOpenLibraryHost;        // "openlibrary.org"
extern const char *const kOpenLibraryCoversHost;  // "covers.openlibrary.org"

/** Longest title or author text sent in a search [GUESS: enough to identify a book]. */
const std::size_t kMaxQueryTextBytes = 200;

/**
 * True for a URL the app may request: "https://" + exactly kOpenLibraryHost or
 * kOpenLibraryCoversHost (ASCII case ignored, optional ":443"), then a path starting with
 * '/'. Refused: other schemes or hosts, user info ('@'), other ports, white space, control
 * characters, backslashes and non-ASCII bytes.
 */
bool isAllowedOpenLibraryUrl(const std::string &url);

/**
 * The URL a redirect leads to: `location` when it is an absolute allowed URL, or `location`
 * on the host of `base` when it is an absolute path ("/books/OL1M.json"). Anything else
 * (another host, a relative or protocol-relative path, http) gives "".
 */
std::string resolveRedirect(const std::string &base, const std::string &location);

/** `text` percent-encoded for a query value: unreserved characters kept, every other byte %XX. */
std::string percentEncode(const std::string &text);

/** The edition URL of an ISBN ("https://openlibrary.org/isbn/<digits>.json"); "" when `isbn` is not valid. */
std::string isbnLookupUrl(const std::string &isbn);

/**
 * The search URL for a title and an optional author (each cleaned and cut to
 * kMaxQueryTextBytes), asking only for the fields the mapping reads and at most
 * kMaxLookupCandidates results. "" when the title is empty once cleaned.
 */
std::string searchUrl(const std::string &title, const std::string &author);

/** The medium cover image of a cover id (covers.openlibrary.org, "?default=false" so a missing cover is a 404); "" for an id <= 0. */
std::string coverImageUrl(long long coverId);

/** One step of a lookup, in the order of the requirements: ISBN first, then title + author, then title. */
enum LookupStepKind { kStepIsbn, kStepTitleAuthor, kStepTitle };

struct LookupStep {
    LookupStepKind kind;
    std::string url;
};

/**
 * The requests a lookup for a book with these stored details may make: the ISBN step when the
 * ISBN is valid, the title + author search when both are present, and the title-only search
 * when the title is present. At most three; empty when there is nothing to look up.
 */
std::vector<LookupStep> planLookup(const EditableFields &stored);

/**
 * True when a step can be skipped given the search results found so far: the title-only search
 * only runs when the title + author search found nothing (so a lookup stays at 1 to 2
 * requests in the usual case).
 */
bool skipLookupStep(LookupStepKind kind, std::size_t searchResultsSoFar);

} // namespace core
} // namespace berryreader

#endif

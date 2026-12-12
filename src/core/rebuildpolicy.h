#ifndef BERRYREADER_CORE_REBUILDPOLICY_H
#define BERRYREADER_CORE_REBUILDPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

namespace berryreader {
namespace core {

/** Names used in `books.metadata_locked_fields` for the fields a parse fills (schema v1). */
extern const char *const kFieldTitle;
extern const char *const kFieldAuthor;
extern const char *const kFieldIsbn;
extern const char *const kFieldLanguage;

/**
 * True when `field` is listed in `lockedFields`, a comma separated list of field names
 * (surrounding spaces ignored, ASCII case ignored). A field the user edited by hand is locked
 * and must survive a rebuild. An empty `field` is never locked.
 */
bool isMetadataFieldLocked(const std::string &lockedFields, const std::string &field);

/**
 * True for a cover that did not come from the book file and must never be replaced or deleted
 * by a rebuild: `cover_source` "user" (chosen by the user) or "openlibrary" (fetched on request).
 */
bool isCoverProtected(const std::string &coverSource);

/**
 * The `cover_source` to store after a rebuild: a protected cover keeps its source; otherwise
 * "embedded" when the parse wrote a cover and "none" when it did not.
 */
std::string coverSourceAfterRebuild(const std::string &current, bool coverWritten);

} // namespace core
} // namespace berryreader

#endif

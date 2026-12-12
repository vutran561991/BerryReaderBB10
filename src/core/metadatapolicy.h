#ifndef BERRYREADER_CORE_METADATAPOLICY_H
#define BERRYREADER_CORE_METADATAPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

#include "bookstate.h"

namespace berryreader {
namespace core {

/**
 * How a manual edit of a book's details or cover ended. The platform maps a
 * code to a translated text; `bookEditResultName` is the stable name for the log.
 */
enum BookEditResult {
    kEditOk,
    kEditNoSuchBook,   ///< The id is not a book of the library.
    kEditBookBusy,     ///< The book is QUEUED or PROCESSING: its row is being written by the importer.
    kEditBadTitle,     ///< The title is empty once cleaned.
    kEditBadIsbn,      ///< Not empty, and not a valid ISBN-10 or ISBN-13 (check digit included).
    kEditBadLanguage,  ///< Not empty, and not a plausible language tag.
    kEditBadImage,     ///< The cover file is missing, too large, not JPEG/PNG/GIF, or cannot be decoded.
    kEditDatabase,     ///< A statement failed.
    kEditFiles         ///< The cover files could not be written.
};

/** Stable English name of a result, e.g. "bad_isbn". */
const char *bookEditResultName(BookEditResult result);

/** The four descriptive fields a user can edit (the same ones a parse fills; names in rebuildpolicy.h). */
struct EditableFields {
    std::string title;
    std::string author;
    std::string isbn;      ///< Digits only (an ISBN-10 may end in 'X'), or empty.
    std::string language;  ///< A language tag such as "vi" or "en-US", or empty.
};

/** One of the four EditableFields (the order of the UI and of the Open Library proposals). */
enum MetadataField {
    kMetadataTitle,
    kMetadataAuthor,
    kMetadataIsbn,
    kMetadataLanguage,
    kMetadataFieldCount
};

/** The stored field name (rebuildpolicy.h: kFieldTitle, ...) of a field; "" for kMetadataFieldCount. */
const char *metadataFieldName(MetadataField field);

/** The value of one field of `fields`. */
const std::string &fieldValue(const EditableFields &fields, MetadataField field);

/** Sets one field of `fields`. */
void setFieldValue(EditableFields *fields, MetadataField field, const std::string &value);

/**
 * Cleans and validates one field with the rules of cleanEditedFields (the title is required,
 * the ISBN must be valid, the language must look like a tag; author, ISBN and language may be
 * empty). `clean` is only set on kEditOk. cleanEditedFields is this function applied to each
 * field, so a value from Open Library that passes here is stored exactly as a typed one.
 */
BookEditResult cleanEditedField(MetadataField field, const std::string &raw, std::string *clean);

/** Largest cover image file accepted from the user, in bytes [GUESS: 20 MB; the pixel limit is the real bound]. */
const long long kMaxUserCoverFileBytes = 20LL * 1024 * 1024;

/**
 * Cleans and validates what the user typed. Control characters and runs of white space become one
 * space and the ends are trimmed (core::cleanText); the title and author are cut to their limits
 * (core::kMaxTitleBytes, kMaxAuthorBytes). Rules:
 *  - the title is required (kEditBadTitle when empty);
 *  - the author may be empty;
 *  - the ISBN may be empty, otherwise it must be a valid ISBN-10 or ISBN-13 and is stored as digits
 *    only (hyphens and spaces are dropped; kEditBadIsbn otherwise);
 *  - the language may be empty, otherwise it must pass core::isValidLanguageTag
 *    (kEditBadLanguage otherwise).
 * `clean` is only set on kEditOk. Nothing from `raw` is trusted: the stored values are the cleaned ones.
 */
BookEditResult cleanEditedFields(const EditableFields &raw, EditableFields *clean);

/**
 * The stored values of a book in the form cleanEditedFields gives them, field by field, so a
 * stored value that is not in clean form (for example an ISBN with hyphens, or a title with a
 * double space) compares equal to what a Save of the unchanged page would store.
 * Each field is cleaned on its own and never refused: a field that cleanEditedFields
 * would refuse (an empty title, an invalid ISBN or language) keeps its cleaned text. For any
 * input that cleanEditedFields accepts, the result equals its output. Idempotent.
 */
EditableFields cleanStoredFields(const EditableFields &stored);

/**
 * The new `metadata_locked_fields` after an edit: `currentLocked` plus the name of every field
 * whose value differs between `before` and `after` (a hand-edited field is locked, so a rebuild
 * keeps it). A field that did not change is not added; a field already locked stays locked, and
 * names this function does not know stay in the list.
 */
std::string lockEditedFields(const std::string &currentLocked, const EditableFields &before,
                             const EditableFields &after);

/**
 * True when a save must write: at least one of the four fields differs between `before` (the
 * stored values, put through cleanStoredFields first) and `after` (the cleaned values, from
 * cleanEditedFields). Decides on the
 * values, never on the lock list, because a field that is already locked can be edited
 * again (title A to B, then B to C) without the lock list changing.
 */
bool hasEditedChanges(const EditableFields &before, const EditableFields &after);

/** True when any of the four editable fields is listed in `lockedFields`. */
bool hasLockedFields(const std::string &lockedFields);

/** True when the details and the cover of a book may be edited: every state. */
bool isBookEditable(BookState state);

/** True for the image formats a user cover may have: "jpeg", "png" or "gif" (as QImageReader names them; ASCII case ignored). */
bool isAcceptableCoverFormat(const std::string &format);

/** True when a cover file of `bytes` is worth decoding: not empty and at most kMaxUserCoverFileBytes. */
bool isAcceptableCoverFileSize(long long bytes);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_IMPORTPOLICY_H
#define BERRYREADER_CORE_IMPORTPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>

#include "bookmodel.h"

namespace berryreader {
namespace core {

/** How one import ended. */
enum ImportStatus {
    kImportDone,       ///< Copied, hashed, row inserted, original moved into the library.
    kImportDuplicate,  ///< A non-FAILED book with the same SHA-256 exists; nothing was kept.
    kImportCancelled,  ///< Cancelled before the book was stored, or while it was parsed; nothing was kept.
    kImportFailed      ///< See ImportError. Nothing is kept, except a book that was stored but could not be parsed: it stays as a FAILED row.
};

/** Why an import failed. The UI maps each code to a translated text. */
enum ImportError {
    kImportErrorNone,
    kImportErrorSourceUnreadable,  ///< Missing, not a regular file, or cannot be opened.
    kImportErrorSourceEmpty,       ///< Zero bytes.
    kImportErrorUnsupportedFormat, ///< The file name has no supported extension.
    kImportErrorNoSpace,           ///< Not enough free space for the copy plus the margin.
    kImportErrorCopy,              ///< Reading the source or writing the staging copy failed.
    kImportErrorDatabase,          ///< The book row could not be read or written.
    kImportErrorMove,              ///< The staged file could not be moved into the library.
    kImportErrorProtected,         ///< DRM or a password: the book cannot be opened.
    kImportErrorTooLarge,          ///< A ZIP safety limit was exceeded.
    kImportErrorInvalidBook,       ///< Damaged, not a valid book, or without readable content.
    kImportErrorUnpack,            ///< The unpacked book or its cover could not be written.
    kImportErrorNoSuchBook,        ///< A rebuild was asked for a book that is not in the library.
    kImportErrorNoOriginal         ///< A rebuild found no original file in library/<id>/original/.
};

/** Stable English name of an error code for the log, e.g. "no_space". */
const char *importErrorName(ImportError error);

/** How a failed parse is reported as an import error (Protected, TooLarge, InvalidBook or Unpack). */
ImportError importErrorForParse(ParseError error);

/** Copy buffer size: 64 KB, so memory stays flat whatever the book size. */
const int kImportChunkBytes = 64 * 1024;

/** Free-space margin on top of the source size [GUESS: 20%, tune on the device]. */
const int kImportSpaceMarginPercent = 20;

/** Outcome of the free-space check. */
enum SpaceDecision {
    kSpaceOk,
    kSpaceTooLittle,
    kSpaceUnknown  ///< The free space could not be read (negative value from the platform).
};

/**
 * Bytes that must be free before importing a file of `sourceBytes`: the size plus
 * kImportSpaceMarginPercent, rounded up. Returns -1 for a negative size.
 */
long long requiredFreeBytes(long long sourceBytes);

/**
 * Compares the free space with requiredFreeBytes(sourceBytes).
 * @param availableBytes free bytes reported by the platform; negative means "unknown"
 */
SpaceDecision checkFreeSpace(long long sourceBytes, long long availableBytes);

/**
 * Whole percent 0..100 of `done` out of `total`. A total of 0 or less gives 0; values
 * are clamped, so a source that grows while it is copied never reports more than 100.
 */
int progressPercent(long long done, long long total);

/** Lower-case hex text of `length` bytes (a SHA-256 digest gives 64 characters). */
std::string toHex(const unsigned char *data, std::size_t length);

/**
 * The book format for a source file name, from its extension (case-insensitive):
 * "epub", "txt", "mobi", "prc" or "azw3". Returns an empty string for anything else.
 */
std::string bookFormatForName(const std::string &fileName);

/** Longest file name, in bytes, that sanitizeFileName produces. */
const std::size_t kMaxStoredNameBytes = 100;

/**
 * Turns an untrusted source file name (UTF-8) into a safe single path component for
 * `original/`: drops any folder part, replaces control characters and `/ \ : * ? " < > |`
 * with '_', trims leading and trailing dots and spaces, and shortens the name to
 * kMaxStoredNameBytes on a UTF-8 character boundary while keeping a short extension.
 * A name that ends up empty becomes "book" (plus the extension when there is one).
 */
std::string sanitizeFileName(const std::string &name);

/**
 * True for a UUID text without braces: 36 characters, '-' at positions 8, 13, 18 and 23,
 * hex digits elsewhere. Book IDs and staging folder IDs must pass before they become part
 * of a path, so an ID can never climb out of its folder.
 */
bool isValidBookId(const std::string &id);

/** "library/<id>" relative to the data root, or "" when the ID is not valid. */
std::string bookFolderPath(const std::string &bookId);

/** "library/<id>/original" relative to the data root, or "" when the ID is not valid. */
std::string originalFolderPath(const std::string &bookId);

/** "tmp/import-<id>" relative to the data root, or "" when the ID is not valid. */
std::string stagingFolderPath(const std::string &stagingId);

/** "covers/<bookId>" relative to the data root (cover.jpg and thumb.jpg), or "" when the ID is not valid. */
std::string coverFolderPath(const std::string &bookId);

/**
 * "tmp/extract-<bookId>" relative to the data root (raw ZIP extraction of one book),
 * or "" when the ID is not valid.
 */
std::string extractFolderPath(const std::string &bookId);

/**
 * "library/<id>/content" relative to the data root: the sanitised chapters, images and
 * stylesheets of one book (derived, rebuildable), or "" when the ID is not valid.
 */
std::string contentFolderPath(const std::string &bookId);

/**
 * "tmp/content-<id>" relative to the data root: where content/ is built before it is moved
 * into place, or "" when the ID is not valid. Same file system as the library, so the
 * final move is one rename.
 */
std::string contentStagingFolderPath(const std::string &bookId);

/**
 * True for a non-empty generation token (1..64 ASCII letters, digits, '-' or '_').
 * Rejects '.', '..', slashes and whitespace so a generation ID can never traverse folders.
 */
bool isValidGenerationId(const std::string &generation);

/** Legacy layout (before BBIF moved to the shared root): "library/<id>/optimized" relative to the data root, or "" when invalid. BBIF now lives under the shared root, see bbifBookRelativePath. */
std::string optimizedFolderPath(const std::string &bookId);

/** Legacy layout (before BBIF moved to the shared root): "library/<id>/optimized/<generation>", or "" when invalid. See bbifGenerationRelativePath. */
std::string optimizedGenerationPath(const std::string &bookId, const std::string &generation);

/** "library/<id>/cache/layout" relative to the data root, or "" when invalid. */
std::string layoutCacheFolderPath(const std::string &bookId);

/** Legacy layout (before BBIF moved to the shared root): "tmp/bbif-<id>", or "" when invalid. See bbifStagingRelativePath. */
std::string bbifStagingFolderPath(const std::string &bookId);

} // namespace core
} // namespace berryreader

#endif

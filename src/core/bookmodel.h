#ifndef BERRYREADER_CORE_BOOKMODEL_H
#define BERRYREADER_CORE_BOOKMODEL_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>
#include <vector>

#include "zippolicy.h"

namespace berryreader {
namespace core {

/**
 * Why parsing a book package failed. The platform maps a code to a
 * translated text for the user and stores `parseErrorName` in `books.state_error`.
 */
enum ParseError {
    kParseOk,
    kParseErrorInvalid,    ///< Not a valid book: missing or unreadable container, OPF or XML.
    kParseErrorNoContent,  ///< Valid package, but no readable chapter (empty spine).
    kParseErrorDrm,        ///< DRM (EPUB encryption.xml lists more than font obfuscation).
    kParseErrorPassword,   ///< The archive itself is password protected.
    kParseErrorTooLarge,   ///< A safety limit of the ZIP layer was exceeded.
    kParseErrorUnpack,     ///< The unpacked files or the cover could not be written.
    kParseErrorCancelled,  ///< The caller asked to stop.
    kParseErrorThread      ///< Called on the UI thread (platform guard).
};

/** Stable English name of an error code for the log and `state_error`, e.g. "drm". */
const char *parseErrorName(ParseError error);

/** How a failure of the safe ZIP layer is reported as a parse error. */
ParseError parseErrorForZip(ZipError error);

/** The descriptive fields of a book. Text is UTF-8, cleaned and bounded; any field may be empty. */
struct BookMetadata {
    std::string title;     ///< Falls back to the file name when the package has none.
    std::string author;    ///< Authors joined with ", ".
    std::string language;  ///< Language tag as written in the package, e.g. "vi" or "en-US".
    std::string isbn;      ///< Digits only (a valid ISBN-10 or ISBN-13), or empty.
};

/**
 * One reading-order item. `href` is the path of the chapter inside the package archive
 * ('/'-separated, percent-decoded, no leading '/'): the same text is the chapter key of
 * the reading anchor.
 */
struct SpineItem {
    SpineItem() : charCount(0) {}

    std::string href;
    std::string title;           ///< From the table of contents when it points here, else empty.
    unsigned long charCount;     ///< Text characters, an estimate from the raw markup (see TextCounter).
};

/** One table-of-contents entry. `href` is an archive path like SpineItem::href. */
struct TocEntry {
    TocEntry() : level(0) {}

    int level;                   ///< 0 for top level entries.
    std::string title;
    std::string href;
    std::string fragment;        ///< Text after '#', possibly empty.
};

/** Where the cover image is inside the archive; an empty `href` means "no cover found". */
struct CoverRef {
    std::string href;
    std::string mediaType;       ///< "image/jpeg", "image/png" or "image/gif".
};

/**
 * The result of parsing one book: metadata, reading order, table of contents and the
 * cover reference. It knows nothing about the renderer, QML or the storage layout
 * so every format parser (EPUB now, MOBI later) fills the
 * same model.
 */
struct BookModel {
    BookMetadata metadata;
    std::vector<SpineItem> spine;
    std::vector<TocEntry> toc;
    CoverRef cover;
    /** What was missing or skipped, English, for the log; never shown as is. */
    std::vector<std::string> warnings;
};

} // namespace core
} // namespace berryreader

#endif

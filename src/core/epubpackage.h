#ifndef BERRYREADER_CORE_EPUBPACKAGE_H
#define BERRYREADER_CORE_EPUBPACKAGE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The XML reading itself (QXmlStreamReader) is in src/platform/epubxml.*; this file turns
// what it read into a BookModel and holds every rule that does not need an XML reader, so
// host tests cover it.

#include <cstddef>
#include <set>
#include <string>
#include <vector>

#include "bookmodel.h"

namespace berryreader {
namespace core {

/** Bounds on untrusted package data (an EPUB cannot make the parser allocate without limit). */
const std::size_t kMaxPackageXmlBytes = 4 * 1024 * 1024;  ///< OPF, NCX or nav document.
const std::size_t kMaxContainerXmlBytes = 64 * 1024;      ///< META-INF/container.xml.
const std::size_t kMaxSpineItems = 5000;
const std::size_t kMaxTocEntries = 10000;
const int kMaxTocLevel = 8;
const std::size_t kMaxTitleBytes = 500;
const std::size_t kMaxAuthorBytes = 500;
const std::size_t kMaxTocTitleBytes = 300;
const std::size_t kMaxAuthors = 20;

/** One `<item>` of the OPF manifest. */
struct OpfItem {
    std::string id;
    std::string href;        ///< As written (relative to the OPF, possibly percent-encoded).
    std::string mediaType;
    std::string properties;  ///< Space separated, e.g. "nav" or "cover-image".
};

/** What the OPF file says, unvalidated (all text is as read from the XML). */
struct OpfPackage {
    std::vector<std::string> titles;       ///< `dc:title` values, in order.
    std::vector<std::string> creators;     ///< `dc:creator` values, in order.
    std::vector<std::string> languages;    ///< `dc:language` values, in order.
    std::vector<std::string> identifiers;  ///< `dc:identifier` values, in order.
    std::vector<OpfItem> manifest;
    std::vector<std::string> spineIdrefs;  ///< `itemref idref` values, in reading order.
    std::string spineTocId;                ///< `spine toc="..."` (EPUB 2 NCX item id).
    std::string coverMetaId;               ///< `meta name="cover" content="..."` (EPUB 2).
};

/** One entry read from a nav document or an NCX, before its link is resolved. */
struct NavEntry {
    NavEntry() : level(0) {}

    int level;               ///< Nesting depth, 0 for top level.
    std::string title;
    std::string href;        ///< Relative to the document it came from.
};

/** Everything buildBookModel needs. */
struct PackageInput {
    PackageInput() : files(0) {}

    std::string opfPath;     ///< Archive path of the OPF; its folder is the base of the manifest.
    std::string fileName;    ///< Name of the book file, the last resort for the title.
    OpfPackage opf;
    std::vector<NavEntry> toc;   ///< From the nav document or the NCX; may be empty.
    std::string tocPath;         ///< Archive path of the document `toc` came from.
    /**
     * Paths of the files that exist in the unpacked book (archive paths). When set, a spine
     * item or the cover that points elsewhere is dropped with a warning; when null every
     * resolvable link is trusted.
     */
    const std::set<std::string> *files;
};

/**
 * Resolves a link found in the document at archive path `baseFile` to an archive path.
 * Percent escapes are decoded, a query is dropped and the fragment is returned apart.
 * Refused (false): empty links, a URL scheme or network path ("http:", "//host"), a leading
 * '/', a link that climbs above the archive root, and any path core::checkEntryName refuses.
 * The decoded text is checked again: a control character or a backslash, or a ':' in the
 * first segment of the result (an escaped scheme such as "..%2Fjavascript%3A..."), is refused,
 * so the returned path is always safe to write as a relative URL. Escapes are decoded once:
 * "%253A" gives the literal text "%3A", never a ':'.
 * @param path     receives the normalised archive path
 * @param fragment receives the decoded text after '#' (may be empty); may be null
 */
bool resolveHref(const std::string &baseFile, const std::string &href, std::string *path,
                 std::string *fragment);

/** True when the space separated `list` (an OPF `properties` value) holds `token`. */
bool hasToken(const std::string &list, const std::string &token);

/** The manifest item with this id, or null (also for an empty id). */
const OpfItem *findItemById(const OpfPackage &opf, const std::string &id);

/** The folder part of an archive path: "a/b/c.opf" gives "a/b", "c.opf" gives "". */
std::string folderOf(const std::string &path);

/**
 * Untrusted text made safe for display and storage: control characters and runs of white
 * space become one space, the ends are trimmed, and the text is cut to `maxBytes` on a
 * UTF-8 character boundary. The bytes are not otherwise validated.
 */
std::string cleanText(const std::string &raw, std::size_t maxBytes);

/**
 * The digits of an ISBN found in an identifier ("urn:isbn:978-0-306-40615-7" and
 * "ISBN 0306406152" both work), or "" when it is not a valid ISBN-10 or ISBN-13 (check
 * digit included). An ISBN-10 ends in a digit or 'X'.
 */
std::string normalizeIsbn(const std::string &identifier);

/** True for a plausible language tag: 1 to 35 characters of letters, digits and '-', starting with a letter. */
bool isValidLanguageTag(const std::string &tag);

/** A title made from a file name: the extension dropped, '_' as space, cleaned. May be empty. */
std::string titleFromFileName(const std::string &fileName);

/** True for a manifest item that can be a chapter (XHTML or HTML), by media type or extension. */
bool isDocumentItem(const std::string &mediaType, const std::string &href);

/**
 * "image/jpeg", "image/png" or "image/gif" for a cover candidate (the media type, or the
 * extension when the manifest has none), otherwise "".
 */
std::string coverMediaType(const std::string &mediaType, const std::string &href);

/**
 * Archive path of the EPUB 3 navigation document (manifest item with the "nav" property),
 * or "" when there is none or its link is not usable.
 */
std::string navDocumentPath(const OpfPackage &opf, const std::string &opfPath);

/**
 * Archive path of the EPUB 2 NCX (the item named by `spine toc`, else the first item with
 * media type application/x-dtbncx+xml), or "" when there is none or its link is not usable.
 */
std::string ncxDocumentPath(const OpfPackage &opf, const std::string &opfPath);

/**
 * Builds the model: validates and cleans the metadata, resolves the reading order,
 * the table of contents and the cover reference. Missing or broken fields degrade instead
 * of failing: no title becomes the file name, no author or language stays empty, a spine
 * item that is unknown, not a document, unsafe or missing is skipped, a table-of-contents
 * entry with an unusable link is skipped. Every skip adds a line to `model->warnings`.
 * Character counts are left at 0 (the platform counts them from the files).
 * @return kParseOk, or kParseErrorNoContent when no readable chapter is left
 */
ParseError buildBookModel(const PackageInput &input, BookModel *model);

} // namespace core
} // namespace berryreader

#endif

#ifndef BERRYREADER_CORE_BBIFROWS_H
#define BERRYREADER_CORE_BBIFROWS_H
// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// A registered book has no chapter and no TOC rows; they come from the BBIF
// manifest and toc.json when a generation is activated. These helpers map the parsed BBIF files to the
// rows of the `chapters` and `toc` tables, so the mapping is host-tested and the platform only stores.
#include <string>
#include <vector>

#include "bbifmanifest.h"

namespace berryreader {
namespace core {

/** Most TOC rows stored for one book (bounded: toc.json is untrusted input). */
const std::size_t kMaxStoredTocRows = 20000;

/** One `chapters` row. */
struct ChapterRowData {
    ChapterRowData() : spineIndex(0), charCount(0) {}
    int spineIndex;
    std::string href;
    std::string title;
    int charCount;           ///< Code points of the chapter, clamped to the int range the reader reads.
};

/** One `toc` row: `href` is the chapter href, followed by "#fragment" when the entry has one. */
struct TocRowData {
    TocRowData() : position(0), level(0) {}
    int position;
    int level;
    std::string title;
    std::string href;
};

/**
 * The chapter rows of a manifest: one per chapter entry in manifest order; `spineIndex` is the
 * position in that order (0..n-1 without gaps), so it equals the chapter index of the BBIF index.
 */
std::vector<ChapterRowData> chapterRowsFromManifest(const BbifManifest &manifest);

/**
 * The TOC rows of toc.json, in order. Entries with an empty href are skipped; the level is clamped
 * to 0..kMaxTocLevel; at most kMaxStoredTocRows rows are produced.
 */
std::vector<TocRowData> tocRowsFromBbif(const std::vector<BbifTocEntry> &toc);

} // namespace core
} // namespace berryreader

#endif

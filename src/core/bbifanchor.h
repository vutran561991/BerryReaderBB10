#ifndef BERRYREADER_CORE_BBIFANCHOR_H
#define BERRYREADER_CORE_BBIFANCHOR_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// BBIF logical anchor model (offset_unit = "codepoint"), TOC #fragment resolution,
// and best-effort legacy anchor remapping across EPUB, MOBI 6, and TXT.

#include <cstddef>
#include <string>
#include <vector>

#include "anchor.h"
#include "bbifmanifest.h"

namespace berryreader {
namespace core {

/** Maximum byte length of BbifAnchor::generation or BbifAnchor::contentHash. */
const std::size_t kBbifMetaIdMax = 64;

/** Versioned logical reading position inside a BBIF generation. */
struct BbifAnchor {
    BbifAnchor();

    std::string generation;
    std::string chapterHref;
    int spineIndex;
    unsigned long blockId;
    unsigned long codepointOffset;
    std::string offsetUnit;     ///< Always kOffsetUnitCodepoint ("codepoint").
    std::string snippet;
    std::string contentHash;
};

/** Constructs a bounded, control-character-safe BbifAnchor. */
BbifAnchor makeBbifAnchor(const std::string &generation, const std::string &chapterHref,
                          int spineIndex, unsigned long blockId, unsigned long codepointOffset,
                          const std::string &snippet, const std::string &contentHash);

/** Standalone TOC fragment target for lookup independent of manifest JSON. */
struct BbifFragmentTarget {
    BbifFragmentTarget() : blockId(0), codepointOffset(0) {}
    BbifFragmentTarget(const std::string &href, const std::string &frag,
                       unsigned long blk, unsigned long cp)
        : chapterHref(href), fragment(frag), blockId(blk), codepointOffset(cp) {}

    std::string chapterHref;
    std::string fragment;
    unsigned long blockId;
    unsigned long codepointOffset;
};

/** Resolves `(chapterHref, fragment)` to `(blockId, codepointOffset)` from a fragment table. */
bool resolveTocFragment(const std::vector<BbifFragmentTarget> &targets,
                        const std::string &chapterHref, const std::string &fragment,
                        unsigned long *outBlockId, unsigned long *outCodepointOffset);

/** Overload resolving directly from parsed toc.json entries. */
bool resolveTocFragment(const std::vector<BbifTocEntry> &toc,
                        const std::string &chapterHref, const std::string &fragment,
                        unsigned long *outBlockId, unsigned long *outCodepointOffset);

/** Lightweight slice of one BBIF block used during legacy anchor remapping. */
struct BbifBlockSlice {
    BbifBlockSlice() : blockId(0), cumCodepoints(0), codepointCount(0) {}

    unsigned long blockId;
    unsigned long cumCodepoints;
    unsigned long codepointCount;
    std::string text;
};

/** Streaming visitor called once per block in a chapter during legacy anchor remapping. */
class IBbifSliceVisitor
{
public:
    virtual ~IBbifSliceVisitor() {}
    virtual bool onBlock(const BbifBlockSlice &slice) = 0;
};

/** Chapter text provider for bounded-memory anchor remapping (works on paged BbifReader). */
class IBbifChapterSource
{
public:
    virtual ~IBbifChapterSource() {}
    virtual std::size_t chapterCount() const = 0;
    virtual std::string chapterHref(std::size_t chapterIndex) const = 0;
    virtual std::string chapterContentHash(std::size_t chapterIndex) const = 0;
    virtual unsigned long chapterTotalCodepoints(std::size_t chapterIndex) const = 0;
    virtual bool visitChapterBlocks(std::size_t chapterIndex, IBbifSliceVisitor *visitor) const = 0;
};

/** Result of remapLegacyAnchor(). */
struct BbifRemapResult {
    BbifRemapResult() : ok(false), matchedBySnippet(false), matchedChapterIndex(0) {}

    bool ok;
    BbifAnchor anchor;
    bool matchedBySnippet;
    std::size_t matchedChapterIndex;
};

/**
 * Remaps a legacy Anchor into a BBIF logical anchor:
 *  1. Matches `legacy.chapterHref` (incl. TXT "part-NNNN" and MOBI 6 single-HTML chapters),
 *     falling back to clamped `legacy.spineIndex`.
 *  2. Searches normalized `legacy.snippet` across the chapter's blocks (choosing the match
 *     closest to the proportional position when repeated).
 *  3. Falls back to proportional `legacy.charOffset / legacyChapterChars` mapped onto the
 *     chapter's cumulative code points.
 */
BbifRemapResult remapLegacyAnchor(const Anchor &legacy, const std::string &generation,
                                  const IBbifChapterSource &source,
                                  unsigned long legacyChapterChars = 0);

/** Convenience overload operating on an in-memory vector of chapter blocks (host tests). */
BbifRemapResult remapLegacyAnchorFromSlices(const Anchor &legacy, const std::string &generation,
                                            const std::vector<std::string> &chapterHrefs,
                                            const std::vector<BbifBlockSlice> &chapterBlocks,
                                            const std::string &contentHash = std::string(),
                                            unsigned long legacyChapterChars = 0);

} // namespace core
} // namespace berryreader

#endif

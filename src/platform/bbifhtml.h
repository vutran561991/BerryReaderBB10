#ifndef BERRYREADER_PLATFORM_BBIFHTML_H
#define BERRYREADER_PLATFORM_BBIFHTML_H

#include <cstddef>
#include <string>
#include <vector>

#include "bbifresources.h"
#include "core/bbifwriter.h"
#include "core/linktargets.h"

/** Result of walking one HTML/XHTML chapter into a BbifWriter. */
struct BbifHtmlChapterStats {
    BbifHtmlChapterStats() : ok(false), writeFailed(false), blocksWritten(0), tablesDegraded(0) {}

    bool ok;
    bool writeFailed;
    unsigned long blocksWritten;
    int tablesDegraded;
    std::string contentHash;
    std::string detail;
};

/**
 * Parses an untrusted HTML/XHTML chapter with libxml2 (RECOVER | NONET | NODEFDTD) and
 * streams semantic blocks, inline runs, anchors, and degraded table/footnote notices into
 * `writer`. A link to a chapter of the book is resolved with `resources`; its `#fragment` with
 * `targets` (the anchors of a first pass over the book), or to the top of the chapter without
 * it. Blocking CPU/file work: never on the UI thread.
 */
class BbifHtmlWalker
{
public:
    static BbifHtmlChapterStats convertChapter(
        const char *data, std::size_t size, const std::string &chapterPath,
        unsigned long chapterIndex, BbifResourceWriter *resources,
        berryreader::core::BbifWriter *writer,
        std::vector<berryreader::core::BbifWrittenAnchor> *anchors,
        std::vector<std::string> *warnings,
        const berryreader::core::LinkTargets *targets = 0);
};

#endif

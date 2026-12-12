#ifndef BERRYREADER_DEVTOOLS_EPUBSAMPLES_H
#define BERRYREADER_DEVTOOLS_EPUBSAMPLES_H

// Debug builds only (BR_DEVTOOLS). Test support for the "epub" self-test.

#include <string>
#include <vector>

#include "core/bookmodel.h"

/**
 * One generated EPUB and what parsing it must give. Everything is built in memory from
 * text written for the tests (core/zipfixture builds the archive), so no book content and
 * no binary fixture is stored in the repository. The samples are synthetic: they follow
 * the EPUB 2 and EPUB 3 structures but are not real third-party books.
 */
struct EpubSample {
    EpubSample()
        : expectedError(berryreader::core::kParseOk)
        , spine(0)
        , toc(0)
        , hasCover(false)
        , maxCoverEdge(0)
    {
    }

    std::string name;     ///< Base name; the file is written as "<name>.epub".
    std::string bytes;    ///< The archive.
    berryreader::core::ParseError expectedError;  ///< kParseOk unless the sample must be refused.
    std::string title;    ///< Expected metadata (UTF-8).
    std::string author;
    std::string language;
    std::string isbn;
    std::size_t spine;    ///< Expected number of chapters.
    std::size_t toc;      ///< Expected number of table of contents entries.
    std::string firstTocTitle;               ///< Checked when not empty.
    std::vector<unsigned long> charCounts;   ///< Expected per chapter; checked when not empty.
    bool hasCover;        ///< A usable cover must have been written.
    int maxCoverEdge;     ///< When > 0: cover.jpg must have exactly this long edge.
};

/**
 * The ten parsing samples: EPUB 2 with NCX and cover, EPUB 3 with nested nav and a large
 * JPEG cover, no table of contents, no metadata at all, percent-encoded and Vietnamese
 * file names, broken links, an unusable cover, an entity-declaring (hostile) OPF, an empty
 * reading order and a late XML error. Needs Qt (the cover images are drawn with QImage).
 */
std::vector<EpubSample> epubSamples();

/**
 * A gradient image of `width` x `height` encoded as `format` ("PNG" or "JPEG") with QImage;
 * empty when the encoder is missing. Also used by the "mobi" self-test for its covers.
 */
std::string drawnImage(const char *format, int width, int height);

#endif

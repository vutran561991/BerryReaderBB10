#ifndef BERRYREADER_CORE_SYNTHETICBOOK_H
#define BERRYREADER_CORE_SYNTHETICBOOK_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Deterministic synthetic books for the stress and migration self-tests:
// a 10,000-page equivalent, a huge single paragraph, Vietnamese stacked-diacritic + bidi text,
// a chunk-boundary fixture, an image-heavy fixture and corrupted BBIF copies. The same seed always
// gives the same bytes. Compiled into the host tests and the debug (BR_DEVTOOLS) build only, never
// into a release build. The text is invented filler; no real book content is used or logged.

#include <cstddef>
#include <string>
#include <vector>

#include "bbifformat.h"
#include "bbifwriter.h"

namespace berryreader {
namespace core {

/** Nominal code points per page used to turn a page count into text volume. */
const unsigned long kSyntheticCharsPerPage = 1800;
/** Most pages makePagesBook() accepts (pages * kSyntheticCharsPerPage must fit 32 bits). */
const unsigned long kMaxSyntheticPages = 20000;

/** Small deterministic linear congruential generator (32-bit; identical on every platform). */
class SyntheticRng
{
public:
    explicit SyntheticRng(unsigned long seed) : m_state(seed & 0xFFFFFFFFUL) {}
    /** Next 32-bit value. */
    unsigned long next();
    /** Value in [0, n); 0 when n is 0. */
    unsigned long below(unsigned long n);

private:
    unsigned long m_state;
};

/** Which alphabet a generated sentence uses. */
enum SyntheticText {
    kSynthEnglish = 0,
    kSynthVietnamese,  ///< Precomposed and decomposed stacked diacritics, d-stroke, o/u-horn.
    kSynthMixedBidi    ///< Latin with Hebrew and Arabic runs and digits.
};

/** One generated sentence ending in ". ". */
std::string syntheticSentence(SyntheticRng *rng, SyntheticText kind);

/** Sentences until the text is at least `targetBytes` long (never cuts a UTF-8 sequence). */
std::string syntheticParagraph(SyntheticRng *rng, SyntheticText kind, std::size_t targetBytes);

/** A generated book: chapters, each a list of semantic blocks (paragraphs, headings, images). */
struct SyntheticBook {
    SyntheticBook() : totalBytes(0), totalCodepoints(0) {}
    std::vector<std::vector<BbifBlockData> > chapters;
    unsigned long totalBytes;       ///< UTF-8 bytes of all block text.
    unsigned long totalCodepoints;  ///< Code points of all block text (images excluded).
    /** Pages at kSyntheticCharsPerPage code points per page (rounded up). */
    unsigned long pageEquivalents() const;
    /** Total number of blocks over all chapters. */
    unsigned long blockCount() const;
};

/** Declared pixel size of one generated image block (no pixel data exists). */
struct SyntheticImageSize {
    SyntheticImageSize() : resourceId(0), width(0), height(0) {}
    unsigned long resourceId;
    int width;
    int height;
};

/**
 * `pages` pages of mixed English and Vietnamese paragraphs split over `chapters` chapters, each
 * starting with a heading. Returns false for 0 pages, 0 chapters, more chapters than pages or
 * more than kMaxBbifChapters, or more than kMaxSyntheticPages pages.
 */
bool makePagesBook(unsigned long pages, unsigned long chapters, unsigned long seed,
                   SyntheticBook *out);

/**
 * One chapter with a heading and a single paragraph of at least `paragraphBytes` bytes (the writer
 * splits it at grapheme boundaries with kBlockContinuation) followed by a short closing paragraph.
 * Returns false for 0 bytes or more than 16 MiB.
 */
bool makeHugeParagraphBook(std::size_t paragraphBytes, unsigned long seed, SyntheticBook *out);

/**
 * Fixed Vietnamese and bidi chapters: every stacked-diacritic form, the same words decomposed,
 * Hebrew and Arabic runs inside Latin text, and digits inside right-to-left text.
 */
void makeVietnameseBidiBook(unsigned long seed, SyntheticBook *out);

/**
 * Paragraphs sized so that a BBIF chunk boundary falls inside a paragraph (a kBlockContinuation
 * block that starts a new chunk), with numbered sentences so a loss or repeat is detectable.
 */
void makeChunkBoundaryBook(unsigned long seed, SyntheticBook *out);

/**
 * `images` image blocks with alt text between short paragraphs. `sizes` (optional) receives one
 * declared size per image, every fourth one larger than any decodable illustration.
 */
bool makeImageHeavyBook(unsigned long images, unsigned long seed, SyntheticBook *out,
                        std::vector<SyntheticImageSize> *sizes);

/** Statistics of writeSyntheticBook(). */
struct SyntheticWriteStats {
    SyntheticWriteStats() : blocks(0), chunks(0), chapters(0) {}
    unsigned long blocks;
    unsigned long chunks;
    unsigned long chapters;
};

/** Writes `book` as BBIF v1 (one default style, default chunk and block bounds) into `sink`. */
bool writeSyntheticBook(const SyntheticBook &book, BbifMemorySink *sink,
                        SyntheticWriteStats *stats);

/** Kinds of damage corruptBbif() applies. */
enum SyntheticCorruption {
    kCorruptContentByte = 0,  ///< One flipped byte inside the first chunk payload (CRC mismatch).
    kCorruptIndexByte,        ///< One flipped byte inside the first index record (CRC mismatch).
    kCorruptContentMagic,     ///< Wrong magic in content.bin.
    kCorruptContentTruncate   ///< content.bin cut to half its size.
};

/** Damages a sink written by writeSyntheticBook(). Returns false when the sink is too small. */
bool corruptBbif(BbifMemorySink *sink, SyntheticCorruption kind);

} // namespace core
} // namespace berryreader

#endif

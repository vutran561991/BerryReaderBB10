#ifndef BERRYREADER_CORE_BBIFREADER_H
#define BERRYREADER_CORE_BBIFREADER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Paged random-access reader for BBIF v1 (content.bin, content.idx, styles.bin):
// O(log N) chapter and code-point lookups, single-chunk decoding, and full CRC32 verification.

#include <cstddef>
#include <vector>

#include "bbifformat.h"

namespace berryreader {
namespace core {

/** Random-access byte source for content.bin / content.idx (implemented on memory or QFile). */
class BbifByteSource
{
public:
    virtual ~BbifByteSource() {}

    virtual unsigned long long size() const = 0;
    virtual bool readAt(unsigned long long offset, std::size_t length, unsigned char *out) = 0;
};

/** In-memory byte source for host unit tests. */
class BbifMemorySource : public BbifByteSource
{
public:
    explicit BbifMemorySource(const std::vector<unsigned char> &bytes);

    unsigned long long size() const;
    bool readAt(unsigned long long offset, std::size_t length, unsigned char *out);

private:
    std::vector<unsigned char> m_bytes;
};

/**
 * Bounded, CRC-checked random-access reader over BBIF binary files.
 * Does not load content.idx or content.bin whole into memory.
 */
class BbifReader
{
public:
    BbifReader();

    /**
     * Validates content.bin header, content.idx header/file size, and styles.bin CRC.
     * Caller keeps `contentSource` and `indexSource` alive for the lifetime of this reader.
     */
    bool open(BbifByteSource *contentSource, BbifByteSource *indexSource,
              const unsigned char *stylesData, std::size_t stylesSize);

    bool isOpen() const { return m_open; }
    const BbifContentHeader &contentHeader() const { return m_contentHeader; }
    const BbifIndexHeader &indexHeader() const { return m_indexHeader; }
    const std::vector<BbifStyleEntry> &styles() const { return m_styles; }

    /** Reads and CRC-verifies one 48-byte index record by global blockId. */
    bool readIndexRecord(unsigned long blockId, BbifIndexRecord *out) const;

    /** Reads up to `maxCount` consecutive index records starting at `firstBlockId`. */
    bool readIndexPage(unsigned long firstBlockId, std::size_t maxCount,
                       std::vector<BbifIndexRecord> *out) const;

    /** Binary-searches content.idx for `[firstBlockId, firstBlockId + blockCount)` of a chapter. */
    bool findChapterRange(unsigned long chapterIndex, unsigned long *firstBlockId,
                          unsigned long *blockCount) const;

    /**
     * Binary-searches a chapter's blocks for the block containing `codepointOffset`
     * (clamped to the last block of the chapter when offset >= chapter total).
     */
    bool findBlockAtCodepoint(unsigned long chapterIndex, unsigned long codepointOffset,
                              BbifIndexRecord *out) const;

    /**
     * Resolves a character offset counted from the start of the chapter to the block that holds
     * it and the offset inside that block: `chapterOffset - record.cumCodepoints`, so a chapter
     * offset 1,050 in a block that starts at 1,000 gives block offset 50. An offset past the end
     * of the chapter gives the last block and its length. Blocks without text (images) never hold
     * a character: this is "find the character at an offset", not "open the chapter".
     */
    bool locateChapterOffset(unsigned long chapterIndex, unsigned long chapterOffset,
                             BbifIndexRecord *out, unsigned long *offsetInBlock) const;

    /**
     * The first block of a chapter: where "open the chapter" starts, whatever precedes the first
     * text (images with no characters share the cumulative offset 0 with the first paragraph).
     */
    bool readChapterStart(unsigned long chapterIndex, BbifIndexRecord *out) const;

    /**
     * Index records of the chunks `[centerChunk - 1, centerChunk + 1]` inside one chapter's block
     * range `[firstBlock, firstBlock + blockCount)`, in block order. The first and last record of
     * the wanted chunks are found by binary search (chunk ids never decrease along the index), so
     * the cost is two searches of O(log n) records plus the window itself, not a scan from the
     * start of the chapter. `cancel` (optional) is polled before every read; true stops the call
     * and it returns false.
     */
    bool readWindowIndex(unsigned long firstBlock, unsigned long blockCount,
                         unsigned long centerChunk, bool (*cancel)(void *), void *cancelContext,
                         std::vector<BbifIndexRecord> *out) const;

    /** Reads, CRC-verifies, and unpacks one chunk starting at `chunkFileOffset` in content.bin. */
    bool readChunkAt(unsigned long long chunkFileOffset, BbifChunkHeader *outHeader,
                     std::vector<BbifBlockData> *outBlocks) const;

    /** Reads a single block by global `blockId` via its index record and chunk. */
    bool readBlock(unsigned long blockId, BbifBlockData *outBlock) const;

    /** Verifies every index record CRC and every chunk header/payload CRC in content.bin. */
    bool verifyAllIntegrity() const;

private:
    bool m_open;
    BbifByteSource *m_content;
    BbifByteSource *m_index;
    BbifContentHeader m_contentHeader;
    BbifIndexHeader m_indexHeader;
    std::vector<BbifStyleEntry> m_styles;
};

} // namespace core
} // namespace berryreader

#endif

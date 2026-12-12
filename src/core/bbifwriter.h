#ifndef BERRYREADER_CORE_BBIFWRITER_H
#define BERRYREADER_CORE_BBIFWRITER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Streaming BBIF v2 writer (v2: style 0 is the plain style): splits oversized blocks at grapheme boundaries with
// kBlockContinuation, flushes chunks at semantic block boundaries (target 64 KiB),
// computes CRC32s, and emits content.bin, content.idx, and styles.bin.

#include <cstddef>
#include <string>
#include <vector>

#include "bbifformat.h"

namespace berryreader {
namespace core {

/** Output sink for BbifWriter (implemented in memory for host tests, on QFile for platform). */
class BbifWriteSink
{
public:
    virtual ~BbifWriteSink() {}

    virtual bool writeContent(const unsigned char *data, std::size_t size) = 0;
    virtual bool writeContentHeaderAtStart(const unsigned char header[kBbifHeaderBytes]) = 0;
    virtual bool writeIndex(const unsigned char *data, std::size_t size) = 0;
    virtual bool writeIndexHeaderAtStart(const unsigned char header[kBbifIndexHeaderBytes]) = 0;
    virtual bool writeStyles(const unsigned char *data, std::size_t size) = 0;
};

/** In-memory sink for host unit tests and small fixtures. */
class BbifMemorySink : public BbifWriteSink
{
public:
    bool writeContent(const unsigned char *data, std::size_t size);
    bool writeContentHeaderAtStart(const unsigned char header[kBbifHeaderBytes]);
    bool writeIndex(const unsigned char *data, std::size_t size);
    bool writeIndexHeaderAtStart(const unsigned char header[kBbifIndexHeaderBytes]);
    bool writeStyles(const unsigned char *data, std::size_t size);

    std::vector<unsigned char> contentBin;
    std::vector<unsigned char> contentIdx;
    std::vector<unsigned char> stylesBin;
};

/** Anchor resolution entry emitted while writing blocks (for TOC #fragment resolution). */
struct BbifWrittenAnchor {
    BbifWrittenAnchor() : chapterIndex(0), blockId(0), codepointOffset(0) {}

    unsigned long chapterIndex;
    std::string id;
    unsigned long blockId;
    unsigned long codepointOffset;
};

/** Why the last BbifWriter call returned false (BbifWriter::lastError()). */
enum BbifWriteError {
    kBbifWriteOk = 0,
    kBbifWriteState,         ///< Called out of order (before begin(), after finish(), bad chapter index).
    kBbifWriteSink,          ///< The output sink refused a write; the writer is unusable.
    kBbifWriteTooManyBlocks, ///< The book reached kMaxBlocksPerBook; the writer is unusable.
    kBbifWriteBlockLimit     ///< One block cannot be represented (see addBlock()); nothing was
                             ///< written for it and the writer stays usable.
};

/**
 * Streaming writer producing content.bin, content.idx, and styles.bin without holding
 * an entire book in memory.
 *
 * A chunk is closed when the next block would push either its text over the target text size or
 * its whole encoded payload (block headers, text, inline runs and anchors) over the payload limit,
 * so every chunk written passes the checks of BbifReader::readChunkAt(): the limit
 * (kMaxBbifChunkPayloadBytes) is the one the reader uses.
 */
class BbifWriter
{
public:
    explicit BbifWriter(BbifWriteSink *sink,
                        std::size_t targetChunkBytes = kMaxBbifChunkTextBytes,
                        std::size_t maxBlockBytes = kMaxBlockTextBytes);

    /**
     * Initializes output streams with placeholder headers and reserves the plain (default)
     * style as styleId 0, so a block with the default styleId is regular weight whatever
     * inline style the book registers first. Must be called first.
     */
    bool begin();

    /**
     * Registers or deduplicates a style and returns its styleId. The plain style is always 0
     * (reserved by begin()); any other style gets 1 or more. When the table is full
     * (kMaxBbifStyles) a new style is not stored and 0 (plain) is returned.
     */
    unsigned long addStyle(const BbifStyleEntry &style);

    /** Starts a chapter (`chapterIndex` must be 0, 1, 2, ... in order). */
    bool beginChapter(unsigned long chapterIndex);

    /**
     * Adds one semantic block to the current chapter, splitting oversized text at grapheme
     * cluster boundaries (`kBlockContinuation`) and flushing chunks at target size. A block whose
     * inline runs or anchors exceed the per-block limits is split the same way. An image block
     * with an oversized alt text keeps the image once and cuts the alt text (kBlockDegraded).
     * @param emittedAnchors optional; appended with resolved (blockId, codepointOffset) anchors
     * @return false when the block cannot be represented (an anchor identifier outside 1..256
     *         bytes, a run outside its text, too many runs or anchors on a block with no text to
     *         split): lastError() is kBbifWriteBlockLimit, nothing of the block was written and
     *         the writer can go on with the next block. Any other failure makes the writer unusable.
     */
    bool addBlock(const BbifBlockData &block,
                  std::vector<BbifWrittenAnchor> *emittedAnchors = 0);

    /** Flushes pending chunk, writes styles.bin, and finalizes content/index headers. */
    bool finish();

    unsigned long totalBlocks() const { return m_totalBlocks; }
    /** The limits given to the constructor, after clamping: a writer made with them assigns the
     * same block ids to the same blocks. */
    std::size_t targetChunkBytes() const { return m_targetChunkBytes; }
    std::size_t maxBlockBytes() const { return m_maxBlockBytes; }
    unsigned long chunkCount() const { return m_chunkCount; }
    unsigned long chapterCount() const { return m_chapterCount; }
    unsigned long currentChapterCodepoints() const { return m_chapterCumCodepoints; }
    /** Reason of the last false result, kBbifWriteOk when none. */
    BbifWriteError lastError() const { return m_error; }
    /** Largest encoded payload this writer lets one chunk reach. */
    std::size_t payloadLimitBytes() const { return m_payloadLimit; }

private:
    bool emitSingleBlock(const BbifBlockData &block,
                         std::vector<BbifWrittenAnchor> *emittedAnchors);
    bool splitAndAdd(const BbifBlockData &block, std::size_t sliceBytes,
                     std::vector<BbifWrittenAnchor> *emittedAnchors);
    bool flushChunk();
    bool fail(BbifWriteError error, bool fatal);

    BbifWriteSink *m_sink;
    std::size_t m_targetChunkBytes;
    std::size_t m_maxBlockBytes;
    std::size_t m_payloadLimit;
    BbifWriteError m_error;
    bool m_begun;
    bool m_finished;
    bool m_failed;
    unsigned long m_currentChapter;
    bool m_hasChapter;
    unsigned long m_chapterCount;
    unsigned long m_chapterCumCodepoints;
    unsigned long m_chunkCount;
    unsigned long m_totalBlocks;
    unsigned long long m_currentChunkOffset;
    unsigned long m_chunkBlockCount;
    std::size_t m_chunkTextBytes;
    std::vector<unsigned char> m_chunkPayload;
    std::vector<unsigned char> m_chunkIndexBytes;
    std::vector<BbifStyleEntry> m_styles;
};

} // namespace core
} // namespace berryreader

#endif

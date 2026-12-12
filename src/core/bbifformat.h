#ifndef BERRYREADER_CORE_BBIFFORMAT_H
#define BERRYREADER_CORE_BBIFFORMAT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Canonical binary book store (BBIF v1): fixed-width little-endian
// headers, CRC32 integrity checks, bounded sizes, semantic block types, styles, and
// chunked UTF-8 payload layout with Unicode code-point offsets.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Binary format magic bytes and current version. */
extern const char kBbifMagic[4];
extern const char kBbifIndexMagic[4];
extern const char kBbifStylesMagic[4];
/** Version 2: styles.bin entry 0 is always the plain style (version 1 could make it bold). */
const unsigned int kBbifVersion = 2;
extern const char *const kOffsetUnitCodepoint;

/** Header & fixed record sizes (bytes). */
const std::size_t kBbifHeaderBytes = 24;
const std::size_t kBbifChunkHeaderBytes = 24;
const std::size_t kBbifIndexHeaderBytes = 24;
const std::size_t kBbifIndexRecordBytes = 48;
const std::size_t kBbifStylesHeaderBytes = 16;
const std::size_t kBbifStyleRecordBytes = 24;
const std::size_t kBbifBlockHeaderBytes = 28;
const std::size_t kBbifInlineRunBytes = 24;

/** Chunking & safety bounds (target 64 KiB within 32-128 KiB). */
const std::size_t kMinBbifChunkTextBytes = 32 * 1024;
const std::size_t kMaxBbifChunkTextBytes = 64 * 1024;
const std::size_t kMaxBbifChunkHardBytes = 128 * 1024;
const std::size_t kMaxBlockTextBytes = 32 * 1024;
/**
 * Largest encoded payload of one chunk: block headers, text, inline runs and anchors together.
 * The reader refuses a chunk header above it (decodeChunkHeader) and the writer flushes before a
 * block would push the payload past it, so both use this one number. A single block that passes
 * bbifBlockWithinLimits() is at most 401,436 bytes encoded, always below it.
 */
const std::size_t kMaxBbifChunkPayloadBytes = kMaxBbifChunkHardBytes * 4;
const unsigned long kMaxBlocksPerBook = 500000UL;
const unsigned long kMaxBbifChapters = 10000UL;
const unsigned long kMaxBbifStyles = 65535UL;
const unsigned long kMaxBbifResources = 65535UL;
const unsigned long kMaxBbifInlineRunsPerBlock = 4096UL;
const unsigned long kMaxBbifAnchorsPerBlock = 1024UL;
const unsigned long kBbifNoResource = 0xFFFFFFFFUL;
const unsigned long kBbifNoBlock = 0xFFFFFFFFUL;
const unsigned int kBbifNoChapter = 0xFFFFU;
const unsigned long kBbifFlagCodepointOffsets = 0x0001UL;

/** Semantic block types stored in content.bin. */
enum BbifBlockType {
    kBbifBlockParagraph = 1,
    kBbifBlockHeading1 = 2,
    kBbifBlockHeading2 = 3,
    kBbifBlockHeading3 = 4,
    kBbifBlockHeading4 = 5,
    kBbifBlockHeading5 = 6,
    kBbifBlockHeading6 = 7,
    kBbifBlockQuote = 8,
    kBbifBlockListItem = 9,
    kBbifBlockPreformatted = 10,
    kBbifBlockImage = 11,
    kBbifBlockHorizontalRule = 12,
    kBbifBlockTableFallbackNotice = 13
};

/** Bit flags on BbifBlockData::flags. */
enum BbifBlockFlags {
    kBlockContinuation = 0x0001, ///< Continuation of a grapheme-split oversized paragraph.
    kBlockHasInlineRuns = 0x0002,
    kBlockHasAnchorIds = 0x0004,
    kBlockDegraded = 0x0008      ///< Unsupported source construct degraded cleanly (never dropped).
};

/** Bit flags on BbifInlineRun::flags. */
enum BbifInlineFlags {
    kInlineLink = 0x0001,
    kInlineSuperscript = 0x0002,
    kInlineSubscript = 0x0004,
    kInlineCode = 0x0008
};

/** Text alignment stored in BbifStyleEntry. */
enum BbifTextAlign {
    kBbifAlignInherit = 0,
    kBbifAlignLeft = 1,
    kBbifAlignRight = 2,
    kBbifAlignCenter = 3,
    kBbifAlignJustify = 4
};

/** One entry in styles.bin (24 bytes serialized). */
struct BbifStyleEntry {
    BbifStyleEntry();

    unsigned long styleId;
    unsigned char textAlign;
    unsigned char fontWeight;      ///< 0 = normal, 1 = bold.
    unsigned char fontStyle;       ///< 0 = normal, 1 = italic.
    unsigned char textDecoration;  ///< 0 = none, 1 = underline, 2 = line-through.
    unsigned char listStyle;       ///< 0 = none, 1 = disc, 2 = decimal.
    int marginTopEm100;            ///< Signed 1/100 em.
    int marginBottomEm100;
    int marginLeftEm100;
    int textIndentEm100;
    unsigned int fontSizePct;      ///< 0 = inherit, 100 = 1.0 em.
    unsigned int lineHeightPct;    ///< 0 = inherit.

    bool operator==(const BbifStyleEntry &other) const;
};

/** One inline style/link span inside a block's UTF-8 text. */
struct BbifInlineRun {
    BbifInlineRun();

    unsigned long byteOffset;
    unsigned long byteLength;
    unsigned long styleId;
    unsigned int flags;
    unsigned int targetChapterIndex;     ///< kBbifNoChapter when not a chapter link.
    unsigned long targetBlockId;         ///< kBbifNoBlock when unresolved or top of chapter.
    unsigned long targetCodepointOffset;
};

/** One safe identifier anchor (`id` / `a name`) mapped to a code-point offset within a block. */
struct BbifBlockAnchor {
    BbifBlockAnchor() : codepointOffset(0) {}
    BbifBlockAnchor(const std::string &ident, unsigned long cp)
        : id(ident), codepointOffset(cp) {}

    std::string id;
    unsigned long codepointOffset;
};

/** One decoded or to-be-written semantic block. */
struct BbifBlockData {
    BbifBlockData();

    unsigned long blockId;
    unsigned long chapterIndex;
    BbifBlockType type;
    unsigned int flags;
    unsigned long styleId;
    unsigned long resourceId;    ///< kBbifNoResource when not an image block.
    std::string text;            ///< Normalized UTF-8 text (or image alt text when Image).
    unsigned long codepointCount;
    std::vector<BbifInlineRun> inlineRuns;
    std::vector<BbifBlockAnchor> anchors;
};

/** Serialized header of content.bin. */
struct BbifContentHeader {
    BbifContentHeader();

    unsigned int version;
    unsigned int headerBytes;
    unsigned long chunkCount;
    unsigned long totalBlocks;
    unsigned long flags;
    unsigned long headerCrc32;
};

/** Serialized header of one chunk in content.bin. */
struct BbifChunkHeader {
    BbifChunkHeader();

    unsigned long chunkId;
    unsigned long chapterIndex;
    unsigned long blockCount;
    unsigned long payloadBytes;
    unsigned long textBytes;
    unsigned long payloadCrc32;
};

/** Serialized header of content.idx. */
struct BbifIndexHeader {
    BbifIndexHeader();

    unsigned int version;
    unsigned int recordBytes;
    unsigned long recordCount;
    unsigned long chapterCount;
    unsigned long flags;
    unsigned long headerCrc32;
};

/** One fixed-width 48-byte entry in content.idx. */
struct BbifIndexRecord {
    BbifIndexRecord();

    unsigned long chapterIndex;
    unsigned long blockId;
    unsigned long chunkId;
    unsigned long long chunkFileOffset;
    unsigned long textByteOffset;
    unsigned long textByteLen;
    unsigned long codepointCount;
    unsigned long cumCodepoints;
    unsigned long styleId;
    unsigned long resourceId;
    unsigned long recordCrc32;
};

/** Standard IEEE 802.3 CRC32 (little-endian polynomial 0xEDB88320). */
unsigned long bbifCrc32(const unsigned char *data, std::size_t length);
unsigned long bbifCrc32Update(unsigned long seed, const unsigned char *data, std::size_t length);

/** Little-endian integer codecs (caller verifies buffer size). */
unsigned int bbifReadU16(const unsigned char *p);
int bbifReadI16(const unsigned char *p);
unsigned long bbifReadU32(const unsigned char *p);
unsigned long long bbifReadU64(const unsigned char *p);
void bbifWriteU16(unsigned char *p, unsigned int v);
void bbifWriteI16(unsigned char *p, int v);
void bbifWriteU32(unsigned char *p, unsigned long v);
void bbifWriteU64(unsigned char *p, unsigned long long v);

/** Encode/decode binary headers and records with magic, bounds and CRC32 checks. */
void encodeContentHeader(const BbifContentHeader &header, unsigned char out[kBbifHeaderBytes]);
bool decodeContentHeader(const unsigned char in[kBbifHeaderBytes], BbifContentHeader *out);

void encodeChunkHeader(const BbifChunkHeader &header, unsigned char out[kBbifChunkHeaderBytes]);
bool decodeChunkHeader(const unsigned char in[kBbifChunkHeaderBytes], BbifChunkHeader *out);

void encodeIndexHeader(const BbifIndexHeader &header, unsigned char out[kBbifIndexHeaderBytes]);
bool decodeIndexHeader(const unsigned char in[kBbifIndexHeaderBytes], BbifIndexHeader *out);

void encodeIndexRecord(const BbifIndexRecord &rec, unsigned char out[kBbifIndexRecordBytes]);
bool decodeIndexRecord(const unsigned char in[kBbifIndexRecordBytes], BbifIndexRecord *out);

bool encodeStylesTable(const std::vector<BbifStyleEntry> &styles, std::vector<unsigned char> *out);
bool decodeStylesTable(const unsigned char *data, std::size_t size,
                       std::vector<BbifStyleEntry> *out);

bool encodeBlockPayload(const BbifBlockData &block, std::vector<unsigned char> *out,
                        unsigned long *textOffsetInPayload);
bool decodeBlockPayload(const unsigned char *data, std::size_t size, std::size_t *consumed,
                        unsigned long chapterIndex, BbifBlockData *out);

/**
 * Exact number of bytes encodeBlockPayload() produces for `block`: the 28-byte block header, the
 * text, 24 bytes per inline run and 8 bytes plus the identifier per anchor.
 */
std::size_t bbifBlockEncodedSize(const BbifBlockData &block);

/**
 * True when `block` can be encoded at all: text, run count and anchor count within the format
 * limits, every anchor identifier 1..256 bytes, and every run inside the text.
 */
bool bbifBlockWithinLimits(const BbifBlockData &block);

bool isValidBbifBlockType(unsigned int raw);

} // namespace core
} // namespace berryreader

#endif

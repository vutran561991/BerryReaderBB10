#ifndef BERRYREADER_CORE_LAYOUTCODEC_H
#define BERRYREADER_CORE_LAYOUTCODEC_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The binary form of a laid-out chunk window, stored in the persistent L3
// layout cache (`library/<bookId>/cache/layout/`). File access is in src/platform/layoutdiskcache.

#include <cstddef>
#include <string>
#include <vector>

#include "textlayout.h"

namespace berryreader {
namespace core {

/** Format version of one layout cache file; bump when the byte layout changes. */
const unsigned int kLayoutCacheFormatVersion = 1;
/** Fixed header: magic(4) version(4) payloadBytes(4) payloadCrc32(4). */
const std::size_t kLayoutCacheHeaderBytes = 16;
/** Largest cache file written or accepted (bounds the temp memory of a load): 6 MiB. */
const std::size_t kMaxLayoutCacheFileBytes = 6U * 1024U * 1024U;
/** Most blocks one window may hold (a window is three 64 KiB chunks). */
const std::size_t kMaxLayoutCacheBlocks = 20000;

/** What identifies one cached window: book generation, centre chunk, and layout config. */
struct LayoutCacheKey {
    LayoutCacheKey() : chunkId(0) {}
    LayoutCacheKey(const std::string &gen, unsigned long chunk, const std::string &config)
        : generation(gen), chunkId(chunk), configKey(config) {}

    std::string generation;  ///< BBIF generation (core::isValidGenerationId).
    unsigned long chunkId;   ///< Centre chunk of the laid-out window.
    std::string configKey;   ///< core::layoutConfigKey(); theme colours are not part of it.

    bool operator==(const LayoutCacheKey &other) const;
};

/** Result of decoding one cache file. */
enum LayoutDecodeStatus {
    kLayoutDecodeOk = 0,
    kLayoutDecodeCorrupt,      ///< Bad magic, size, CRC or structure: delete and rebuild.
    kLayoutDecodeWrongVersion, ///< Written by another format version: rebuild.
    kLayoutDecodeKeyMismatch   ///< Valid file for another key (name collision): rebuild.
};

/**
 * File name inside the layout cache folder: `<generation>_<chunkId>_<configKey>.blc`.
 * @return empty when the generation or config key is not made of letters, digits, `-` and `_`
 *         (so a name can never carry a path)
 */
std::string layoutCacheFileName(const LayoutCacheKey &key);

/**
 * Serialises a window: header with CRC32 over the payload, then the key and the blocks.
 * Integers are varints (signed ones zig-zag), so a window is a fraction of its memory size.
 * @return false when there are more than kMaxLayoutCacheBlocks blocks or the file would
 *         exceed kMaxLayoutCacheFileBytes
 */
bool encodeLayoutWindow(const LayoutCacheKey &key, const std::vector<LayoutBlock> &blocks,
                        std::vector<unsigned char> *out);

/**
 * Parses and validates a file written by encodeLayoutWindow(): size bounds, magic, version,
 * payload length, CRC32, the key, and every count against the bytes that remain. `blocks` is
 * only filled on kLayoutDecodeOk.
 */
LayoutDecodeStatus decodeLayoutWindow(const unsigned char *data, std::size_t size,
                                      const LayoutCacheKey &expected,
                                      std::vector<LayoutBlock> *blocks);

/**
 * Estimated memory of a laid-out window in bytes (struct sizes plus vector contents), used to
 * charge it to the layout budget.
 */
unsigned long long estimateLayoutBytes(const std::vector<LayoutBlock> &blocks);

} // namespace core
} // namespace berryreader

#endif

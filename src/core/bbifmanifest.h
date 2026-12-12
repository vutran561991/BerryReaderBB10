#ifndef BERRYREADER_CORE_BBIFMANIFEST_H
#define BERRYREADER_CORE_BBIFMANIFEST_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Serialization and bounded parsing of BBIF manifest.json and toc.json.

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Metadata for one chapter in manifest.json. */
struct BbifChapterEntry {
    BbifChapterEntry();

    unsigned long index;
    std::string href;
    std::string title;
    unsigned long firstBlock;
    unsigned long blockCount;
    unsigned long codepoints;
    std::string contentHash;
};

/** Metadata for one local image resource in manifest.json. */
struct BbifResourceEntry {
    BbifResourceEntry();

    unsigned long id;
    std::string path;      ///< Relative path inside generation dir, e.g. "resources/i0000.jpg".
    std::string mimeType;  ///< "image/jpeg", "image/png", or "image/gif".
    int width;
    int height;
};

/** Parsed manifest.json of one BBIF generation. */
struct BbifManifest {
    BbifManifest();

    unsigned int formatVersion;
    std::string generation;
    std::string sourceSha256;
    std::string offsetUnit;
    unsigned long chunkTargetBytes;
    unsigned long chapterCount;
    unsigned long blockCount;
    std::vector<BbifChapterEntry> chapters;
    std::vector<BbifResourceEntry> resources;
    std::vector<std::string> warnings;
};

/** One entry in toc.json with resolved target block and code-point offset. */
struct BbifTocEntry {
    BbifTocEntry();

    int level;
    std::string title;
    std::string href;
    std::string fragment;
    unsigned long chapterIndex;
    unsigned long blockId;
    unsigned long codepointOffset;
};

/** Serializes `manifest` to compact/readable UTF-8 JSON. */
std::string serializeBbifManifest(const BbifManifest &manifest);

/** Parses `json` into `out` with JsonLimits safety bounds. Returns false on invalid/corrupt data. */
bool parseBbifManifest(const std::string &json, BbifManifest *out);

/** Serializes `toc` entries to UTF-8 JSON. */
std::string serializeBbifToc(const std::vector<BbifTocEntry> &toc);

/** Parses `json` into `out` with JsonLimits safety bounds. Returns false on invalid/corrupt data. */
bool parseBbifToc(const std::string &json, std::vector<BbifTocEntry> *out);

} // namespace core
} // namespace berryreader

#endif

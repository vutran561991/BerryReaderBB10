// Regression tests for the BBIF writer chunk limits (review of b95c352, item 1): the writer used
// to close a chunk by text bytes only, so a chapter of image blocks (no text) made one chunk whose
// encoded payload the reader refuses.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifreader.h"
#include "core/bbifwriter.h"

using namespace berryreader::core;

namespace {

struct ChunkInfo {
    unsigned long blocks;
    unsigned long payloadBytes;
};

/** Walks content.bin chunk by chunk the way the reader does, without decoding blocks. */
std::vector<ChunkInfo> walkChunks(const std::vector<unsigned char> &content)
{
    std::vector<ChunkInfo> out;
    std::size_t off = kBbifHeaderBytes;
    while (off + kBbifChunkHeaderBytes <= content.size()) {
        BbifChunkHeader hdr;
        if (!decodeChunkHeader(&content[off], &hdr)) {
            break;
        }
        ChunkInfo info;
        info.blocks = hdr.blockCount;
        info.payloadBytes = hdr.payloadBytes;
        out.push_back(info);
        off += kBbifChunkHeaderBytes + hdr.payloadBytes;
    }
    return out;
}

BbifBlockData imageBlock(unsigned long resource)
{
    BbifBlockData b;
    b.type = kBbifBlockImage;
    b.resourceId = resource;
    return b;
}

BbifBlockData textBlock(const std::string &text)
{
    BbifBlockData b;
    b.type = kBbifBlockParagraph;
    b.text = text;
    return b;
}

bool openReader(const BbifMemorySink &sink, BbifMemorySource *content, BbifMemorySource *index,
                BbifReader *reader)
{
    (void)content;
    (void)index;
    return reader->open(content, index, sink.stylesBin.empty() ? 0 : &sink.stylesBin[0],
                        sink.stylesBin.size());
}

} // namespace

TEST_CASE("the payload limit is one number for the reader and the writer")
{
    // A single legal block always fits an empty chunk.
    CHECK(kBbifBlockHeaderBytes + kMaxBlockTextBytes +
              kMaxBbifInlineRunsPerBlock * kBbifInlineRunBytes +
              kMaxBbifAnchorsPerBlock * (8 + 256) <
          kMaxBbifChunkPayloadBytes);

    BbifChunkHeader hdr;
    hdr.chunkId = 0;
    hdr.chapterIndex = 0;
    hdr.blockCount = 1;
    hdr.payloadBytes = static_cast<unsigned long>(kMaxBbifChunkPayloadBytes);
    unsigned char raw[kBbifChunkHeaderBytes];
    encodeChunkHeader(hdr, raw);
    CHECK(decodeChunkHeader(raw, 0));
    hdr.payloadBytes = static_cast<unsigned long>(kMaxBbifChunkPayloadBytes) + 1UL;
    encodeChunkHeader(hdr, raw);
    CHECK_FALSE(decodeChunkHeader(raw, 0));
}

TEST_CASE("bbifBlockEncodedSize is the exact size encodeBlockPayload produces")
{
    BbifBlockData b = textBlock("Xin ch\xC3\xA0o");
    BbifInlineRun r;
    r.byteOffset = 0;
    r.byteLength = 3;
    b.inlineRuns.push_back(r);
    b.inlineRuns.push_back(r);
    b.anchors.push_back(BbifBlockAnchor("a", 1));
    b.anchors.push_back(BbifBlockAnchor("note7", 2));
    std::vector<unsigned char> out;
    REQUIRE(encodeBlockPayload(b, &out, 0));
    CHECK(out.size() == bbifBlockEncodedSize(b));
    CHECK(bbifBlockWithinLimits(b));

    b.anchors.push_back(BbifBlockAnchor("", 0));
    CHECK_FALSE(bbifBlockWithinLimits(b));
}

TEST_CASE("a chapter of 25,000 image blocks and one paragraph survives the round trip")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    const unsigned long kImages = 25000UL;
    for (unsigned long i = 0; i < kImages; ++i) {
        REQUIRE(writer.addBlock(imageBlock(i % 7UL)));
    }
    REQUIRE(writer.addBlock(textBlock("Doan van ngan sau 25.000 anh.")));
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() == kImages + 1);

    // Every chunk stays below the payload limit the reader enforces, and it took more than one.
    const std::vector<ChunkInfo> chunks = walkChunks(sink.contentBin);
    REQUIRE(chunks.size() == writer.chunkCount());
    CHECK(chunks.size() > 1);
    unsigned long total = 0;
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        CHECK(chunks[i].payloadBytes <= kMaxBbifChunkPayloadBytes);
        total += chunks[i].blocks;
    }
    CHECK(total == kImages + 1);

    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());

    // Count, order and content: every block is where it was written.
    unsigned long first = 0;
    unsigned long count = 0;
    REQUIRE(reader.findChapterRange(0, &first, &count));
    CHECK(first == 0);
    CHECK(count == kImages + 1);
    BbifBlockData b;
    for (unsigned long id = 0; id < kImages; id += 997) {
        REQUIRE(reader.readBlock(id, &b));
        CHECK(b.blockId == id);
        CHECK(b.type == kBbifBlockImage);
        CHECK(b.resourceId == id % 7UL);
    }
    REQUIRE(reader.readBlock(kImages - 1, &b));
    CHECK(b.type == kBbifBlockImage);
    REQUIRE(reader.readBlock(kImages, &b));
    CHECK(b.type == kBbifBlockParagraph);
    CHECK(b.text == "Doan van ngan sau 25.000 anh.");
}

TEST_CASE("a chunk closes exactly when the next block would pass the payload limit")
{
    // Target 128 KiB gives the writer the full reader limit (512 KiB). A paragraph of 4 bytes is
    // 32 bytes encoded, so 16,384 of them fill the chunk to the byte.
    BbifMemorySink sink;
    BbifWriter writer(&sink, kMaxBbifChunkHardBytes);
    REQUIRE(writer.payloadLimitBytes() == kMaxBbifChunkPayloadBytes);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    const unsigned long perChunk = 16384UL;
    for (unsigned long i = 0; i < perChunk + 1; ++i) {
        REQUIRE(writer.addBlock(textBlock("abcd")));
    }
    REQUIRE(writer.finish());

    const std::vector<ChunkInfo> chunks = walkChunks(sink.contentBin);
    REQUIRE(chunks.size() == 2);
    CHECK(chunks[0].blocks == perChunk);
    CHECK(chunks[0].payloadBytes == kMaxBbifChunkPayloadBytes);  // at the limit, not over it
    CHECK(chunks[1].blocks == 1);

    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());
}

TEST_CASE("one byte past the limit moves the block to the next chunk")
{
    // 1 text byte more on the first block makes the 16,384th block 1 byte too much.
    BbifMemorySink sink;
    BbifWriter writer(&sink, kMaxBbifChunkHardBytes);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    REQUIRE(writer.addBlock(textBlock("abcde")));
    for (unsigned long i = 1; i < 16384UL; ++i) {
        REQUIRE(writer.addBlock(textBlock("abcd")));
    }
    REQUIRE(writer.finish());
    const std::vector<ChunkInfo> chunks = walkChunks(sink.contentBin);
    REQUIRE(chunks.size() == 2);
    CHECK(chunks[0].blocks == 16383UL);
    CHECK(chunks[0].payloadBytes < kMaxBbifChunkPayloadBytes);
    CHECK(chunks[1].blocks == 1);
}

TEST_CASE("blocks that are mostly metadata are chunked by their encoded size")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    // 2 text bytes, 1,000 runs (24,000 bytes) and 20 anchors per block: ~24 KB each, 2 KB of text
    // in the whole chunk, so only the payload rule can close the chunk.
    for (int i = 0; i < 100; ++i) {
        BbifBlockData b = textBlock("ab");
        for (int r = 0; r < 1000; ++r) {
            BbifInlineRun run;
            run.byteOffset = 0;
            run.byteLength = 2;
            run.flags = kInlineLink;
            b.inlineRuns.push_back(run);
        }
        for (int a = 0; a < 20; ++a) {
            b.anchors.push_back(BbifBlockAnchor("anchor-" + std::string(1, static_cast<char>('a' + a)), 0));
        }
        REQUIRE(writer.addBlock(b));
    }
    REQUIRE(writer.finish());
    const std::vector<ChunkInfo> chunks = walkChunks(sink.contentBin);
    CHECK(chunks.size() > 5);
    for (std::size_t i = 0; i < chunks.size(); ++i) {
        CHECK(chunks[i].payloadBytes <= writer.payloadLimitBytes());
    }
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());
    BbifBlockData b;
    REQUIRE(reader.readBlock(99, &b));
    CHECK(b.inlineRuns.size() == 1000);
    CHECK(b.anchors.size() == 20);
}

TEST_CASE("a block with too many runs is split in continuation blocks without losing a run")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    std::string text;
    for (int i = 0; i < 5000; ++i) {
        text += static_cast<char>('a' + (i % 26));
    }
    BbifBlockData b = textBlock(text);
    for (int i = 0; i < 5000; ++i) {
        BbifInlineRun run;
        run.byteOffset = static_cast<unsigned long>(i);
        run.byteLength = 1;
        run.flags = kInlineCode;
        b.inlineRuns.push_back(run);
    }
    REQUIRE(b.inlineRuns.size() > kMaxBbifInlineRunsPerBlock);
    REQUIRE(writer.addBlock(b));
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() >= 2);

    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());
    std::string reassembled;
    std::size_t runs = 0;
    for (unsigned long id = 0; id < writer.totalBlocks(); ++id) {
        BbifBlockData part;
        REQUIRE(reader.readBlock(id, &part));
        CHECK(part.inlineRuns.size() <= kMaxBbifInlineRunsPerBlock);
        CHECK(((part.flags & kBlockContinuation) != 0) == (id != 0));
        reassembled += part.text;
        runs += part.inlineRuns.size();
    }
    CHECK(reassembled == text);
    CHECK(runs == 5000);
}

TEST_CASE("a block that cannot be represented is refused cleanly and the writer goes on")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    REQUIRE(writer.addBlock(textBlock("before")));

    // An image with more anchors than a block may hold has no text to split.
    BbifBlockData tooMany = imageBlock(1);
    for (unsigned long i = 0; i < kMaxBbifAnchorsPerBlock + 1; ++i) {
        tooMany.anchors.push_back(BbifBlockAnchor("id", 0));
    }
    CHECK_FALSE(writer.addBlock(tooMany));
    CHECK(writer.lastError() == kBbifWriteBlockLimit);
    CHECK(writer.totalBlocks() == 1);

    // An anchor identifier longer than 256 bytes, an empty one, and a run outside its text.
    BbifBlockData longId = textBlock("x");
    longId.anchors.push_back(BbifBlockAnchor(std::string(300, 'k'), 0));
    CHECK_FALSE(writer.addBlock(longId));
    BbifBlockData emptyId = textBlock("x");
    emptyId.anchors.push_back(BbifBlockAnchor("", 0));
    CHECK_FALSE(writer.addBlock(emptyId));
    BbifBlockData badRun = textBlock("xy");
    BbifInlineRun run;
    run.byteOffset = 1;
    run.byteLength = 5;
    badRun.inlineRuns.push_back(run);
    CHECK_FALSE(writer.addBlock(badRun));
    CHECK(writer.totalBlocks() == 1);

    // Nothing of those blocks reached the output: the next block and the file are fine.
    REQUIRE(writer.addBlock(textBlock("after")));
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() == 2);
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());
    BbifBlockData b;
    REQUIRE(reader.readBlock(1, &b));
    CHECK(b.text == "after");
}

TEST_CASE("an image with a very long alt text keeps the image once and flags the cut")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    BbifBlockData img = imageBlock(3);
    img.text = std::string(kMaxBlockTextBytes + 4000, 'a');
    REQUIRE(writer.addBlock(img));
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() == 1);
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.verifyAllIntegrity());
    BbifBlockData b;
    REQUIRE(reader.readBlock(0, &b));
    CHECK(b.type == kBbifBlockImage);
    CHECK(b.resourceId == 3);
    CHECK(b.text.size() <= kMaxBlockTextBytes);
    CHECK((b.flags & kBlockDegraded) != 0);
}

TEST_CASE("the style limit holds with the plain style reserved as id 0")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    // Id 0 is taken by the plain style, so kMaxBbifStyles - 1 distinct styles still fit.
    for (unsigned long i = 1; i < kMaxBbifStyles; ++i) {
        BbifStyleEntry s;
        s.textAlign = static_cast<unsigned char>(i & 255UL);  // early fields differ: cheap compare
        s.fontWeight = static_cast<unsigned char>(i >> 8);
        REQUIRE(writer.addStyle(s) == i);
    }
    BbifStyleEntry overflow;
    overflow.textAlign = 255;
    overflow.fontWeight = 255;
    CHECK(writer.addStyle(overflow) == 0UL);  // table full: falls back to the plain style
    CHECK(writer.addStyle(BbifStyleEntry()) == 0UL);

    REQUIRE(writer.beginChapter(0));
    REQUIRE(writer.addBlock(textBlock("full table")));
    REQUIRE(writer.finish());
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(openReader(sink, &content, &index, &reader));
    CHECK(reader.styles().size() == kMaxBbifStyles);
}

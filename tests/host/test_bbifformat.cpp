#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/bbifreader.h"
#include "core/bbifwriter.h"
#include "core/textshaping.h"

using namespace berryreader::core;

TEST_CASE("bbifformat little-endian codecs and CRC32 round-trip")
{
    unsigned char buf[16] = { 0 };
    bbifWriteU16(buf, 0xABCDU);
    CHECK(bbifReadU16(buf) == 0xABCDU);

    bbifWriteI16(buf, -1234);
    CHECK(bbifReadI16(buf) == -1234);
    bbifWriteI16(buf, 1234);
    CHECK(bbifReadI16(buf) == 1234);

    bbifWriteU32(buf, 0x12345678UL);
    CHECK(bbifReadU32(buf) == 0x12345678UL);

    bbifWriteU64(buf, 0x0102030405060708ULL);
    CHECK(bbifReadU64(buf) == 0x0102030405060708ULL);

    const unsigned char hello[] = { '1','2','3','4','5','6','7','8','9' };
    CHECK(bbifCrc32(hello, 9) == 0xCBF43926UL);
    CHECK(bbifCrc32(0, 0) == 0UL);
}

TEST_CASE("BbifWriter and BbifReader round-trip chapters, styles, inline runs, anchors, and chunks")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink, kMinBbifChunkTextBytes, kMaxBlockTextBytes);
    REQUIRE(writer.begin());

    BbifStyleEntry boldStyle;
    boldStyle.fontWeight = 1;
    boldStyle.textAlign = kBbifAlignJustify;
    const unsigned long s1 = writer.addStyle(boldStyle);
    const unsigned long s1Dup = writer.addStyle(boldStyle);
    CHECK(s1 == s1Dup);

    BbifStyleEntry italicStyle;
    italicStyle.fontStyle = 1;
    italicStyle.marginTopEm100 = -50;
    const unsigned long s2 = writer.addStyle(italicStyle);
    CHECK(s2 != s1);
    CHECK(s1 == 1);
    CHECK(s2 == 2);
    boldStyle.styleId = s1;
    italicStyle.styleId = s2;

    REQUIRE(writer.beginChapter(0));
    std::vector<BbifWrittenAnchor> emitted;

    BbifBlockData h1;
    h1.type = kBbifBlockHeading1;
    h1.styleId = s1;
    h1.text = "Ch\xC6\xB0\xC6\xA1ng 1: \xC4\x90\xE1\xBA\xA1i Vi\xE1\xBB\x87t";
    h1.anchors.push_back(BbifBlockAnchor("chap1", 0));
    REQUIRE(writer.addBlock(h1, &emitted));
    REQUIRE(emitted.size() == 1);
    CHECK(emitted[0].chapterIndex == 0);
    CHECK(emitted[0].blockId == 0);
    CHECK(emitted[0].codepointOffset == 0);

    BbifBlockData para;
    para.type = kBbifBlockParagraph;
    para.styleId = s2;
    para.text = "Xin ch\xC3\xA0o th\xE1\xBA\xBF gi\xE1\xBB\x9Bi! ";
    BbifInlineRun link;
    link.byteOffset = 0;
    link.byteLength = 8;
    link.styleId = s2;
    link.flags = kInlineLink;
    link.targetChapterIndex = 1;
    link.targetBlockId = 0;
    link.targetCodepointOffset = 0;
    para.inlineRuns.push_back(link);
    para.anchors.push_back(BbifBlockAnchor("p1", 4));
    REQUIRE(writer.addBlock(para, &emitted));
    REQUIRE(emitted.size() == 2);
    CHECK(emitted[1].blockId == 1);
    CHECK(emitted[1].codepointOffset == 4);

    REQUIRE(writer.beginChapter(1));
    // Push enough blocks to force multiple chunks in chapter 1 (> 32 KiB).
    const std::string filler(5000, 'a');
    for (int i = 0; i < 10; ++i) {
        BbifBlockData b;
        b.type = kBbifBlockParagraph;
        b.text = filler;
        REQUIRE(writer.addBlock(b));
    }
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() == 12);
    CHECK(writer.chunkCount() >= 3);
    CHECK(writer.chapterCount() == 2);

    BbifMemorySource contentSrc(sink.contentBin);
    BbifMemorySource indexSrc(sink.contentIdx);
    BbifReader reader;
    REQUIRE(reader.open(&contentSrc, &indexSrc,
                        sink.stylesBin.empty() ? 0 : &sink.stylesBin[0],
                        sink.stylesBin.size()));
    CHECK(reader.isOpen());
    CHECK(reader.verifyAllIntegrity());
    // begin() reserves the plain style as id 0, so the first added style is id 1.
    CHECK(reader.styles().size() == 3);
    CHECK(reader.styles()[1] == boldStyle);
    CHECK(reader.styles()[2] == italicStyle);

    unsigned long first = 0;
    unsigned long count = 0;
    REQUIRE(reader.findChapterRange(0, &first, &count));
    CHECK(first == 0);
    CHECK(count == 2);
    REQUIRE(reader.findChapterRange(1, &first, &count));
    CHECK(first == 2);
    CHECK(count == 10);
    CHECK(!reader.findChapterRange(2, &first, &count));

    BbifIndexRecord rec;
    REQUIRE(reader.findBlockAtCodepoint(1, 12500, &rec));
    CHECK(rec.chapterIndex == 1);
    CHECK(rec.cumCodepoints <= 12500);
    CHECK(rec.cumCodepoints + rec.codepointCount > 12500);

    BbifBlockData readBack;
    REQUIRE(reader.readBlock(1, &readBack));
    CHECK(readBack.text == para.text);
    CHECK(readBack.codepointCount == codepointCount(para.text));
    REQUIRE(readBack.inlineRuns.size() == 1);
    CHECK(readBack.inlineRuns[0].flags == kInlineLink);
    CHECK(readBack.inlineRuns[0].targetChapterIndex == 1);
    REQUIRE(readBack.anchors.size() == 1);
    CHECK(readBack.anchors[0].id == "p1");
    CHECK(readBack.anchors[0].codepointOffset == 4);
}

TEST_CASE("BbifWriter splits oversized paragraphs at grapheme cluster boundaries")
{
    // Repeat base 'a' + combining acute (U+0301) + combining tilde (U+0303) = 5 bytes per cluster.
    const std::string cluster = std::string("a\xCC\x81\xCC\x83");
    std::string huge;
    while (huge.size() <= kMaxBlockTextBytes + 5000) {
        huge += cluster;
    }

    BbifMemorySink sink;
    BbifWriter writer(&sink, kMaxBbifChunkTextBytes, 2048);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));

    BbifBlockData blk;
    blk.type = kBbifBlockParagraph;
    blk.text = huge;
    blk.anchors.push_back(BbifBlockAnchor("mid", 1000));
    BbifInlineRun run;
    run.byteOffset = 2040;
    run.byteLength = 30;
    run.flags = kInlineCode;
    blk.inlineRuns.push_back(run);

    std::vector<BbifWrittenAnchor> anchors;
    REQUIRE(writer.addBlock(blk, &anchors));
    REQUIRE(writer.finish());
    CHECK(writer.totalBlocks() > 1);
    REQUIRE(anchors.size() == 1);

    BbifMemorySource contentSrc(sink.contentBin);
    BbifMemorySource indexSrc(sink.contentIdx);
    BbifReader reader;
    REQUIRE(reader.open(&contentSrc, &indexSrc, &sink.stylesBin[0], sink.stylesBin.size()));
    REQUIRE(reader.verifyAllIntegrity());

    std::string reassembled;
    for (unsigned long id = 0; id < writer.totalBlocks(); ++id) {
        BbifBlockData part;
        REQUIRE(reader.readBlock(id, &part));
        if (id == 0) {
            CHECK((part.flags & kBlockContinuation) == 0);
        } else {
            CHECK((part.flags & kBlockContinuation) != 0);
        }
        // Every slice must start on a non-combining boundary (not 0xCC 0x81 or 0xCC 0x83).
        CHECK(part.text[0] == 'a');
        reassembled += part.text;
    }
    CHECK(reassembled == huge);
}

TEST_CASE("BbifReader detects CRC corruption and overflow caps cleanly")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    BbifBlockData b;
    b.text = "Hello BBIF integrity";
    REQUIRE(writer.addBlock(b));
    REQUIRE(writer.finish());

    // 1. Corrupt content.bin header CRC.
    {
        std::vector<unsigned char> badContent = sink.contentBin;
        badContent[8] ^= 0x01;
        BbifMemorySource cs(badContent);
        BbifMemorySource is(sink.contentIdx);
        BbifReader r;
        CHECK(!r.open(&cs, &is, &sink.stylesBin[0], sink.stylesBin.size()));
    }
    // 2. Corrupt content.idx record CRC.
    {
        std::vector<unsigned char> badIdx = sink.contentIdx;
        badIdx[kBbifIndexHeaderBytes + 5] ^= 0xFF;
        BbifMemorySource cs(sink.contentBin);
        BbifMemorySource is(badIdx);
        BbifReader r;
        REQUIRE(r.open(&cs, &is, &sink.stylesBin[0], sink.stylesBin.size()));
        CHECK(!r.verifyAllIntegrity());
        BbifIndexRecord rec;
        CHECK(!r.readIndexRecord(0, &rec));
    }
    // 3. Corrupt chunk payload CRC in content.bin.
    {
        std::vector<unsigned char> badContent = sink.contentBin;
        badContent[badContent.size() - 1] ^= 0x55;
        BbifMemorySource cs(badContent);
        BbifMemorySource is(sink.contentIdx);
        BbifReader r;
        REQUIRE(r.open(&cs, &is, &sink.stylesBin[0], sink.stylesBin.size()));
        CHECK(!r.verifyAllIntegrity());
        BbifBlockData out;
        CHECK(!r.readBlock(0, &out));
    }
    // 4. Corrupt styles.bin CRC.
    {
        std::vector<unsigned char> badStyles = sink.stylesBin;
        badStyles[12] ^= 0x01;
        BbifMemorySource cs(sink.contentBin);
        BbifMemorySource is(sink.contentIdx);
        BbifReader r;
        CHECK(!r.open(&cs, &is, &badStyles[0], badStyles.size()));
    }
    // 5. Reject oversized index header count.
    {
        BbifIndexHeader badHdr;
        badHdr.recordCount = kMaxBlocksPerBook + 1;
        unsigned char raw[kBbifIndexHeaderBytes];
        encodeIndexHeader(badHdr, raw);
        CHECK(!decodeIndexHeader(raw, 0));
    }
}

TEST_CASE("bbifmanifest JSON serialization and bounded parsing round-trip")
{
    BbifManifest m;
    m.generation = "g1-abcdef0123456789";
    m.sourceSha256 = "0123456789abcdef";
    m.chapterCount = 1;
    m.blockCount = 4;
    BbifChapterEntry ch;
    ch.index = 0;
    ch.href = "part-0001";
    ch.title = "Chapter \"One\"";
    ch.firstBlock = 0;
    ch.blockCount = 4;
    ch.codepoints = 250;
    ch.contentHash = "a1b2c3d4";
    m.chapters.push_back(ch);
    BbifResourceEntry res;
    res.id = 0;
    res.path = "resources/i0000.jpg";
    res.mimeType = "image/jpeg";
    res.width = 640;
    res.height = 480;
    m.resources.push_back(res);
    m.warnings.push_back("table degraded");

    const std::string json = serializeBbifManifest(m);
    BbifManifest parsed;
    REQUIRE(parseBbifManifest(json, &parsed));
    CHECK(parsed.formatVersion == kBbifVersion);
    CHECK(parsed.generation == m.generation);
    CHECK(parsed.offsetUnit == kOffsetUnitCodepoint);
    REQUIRE(parsed.chapters.size() == 1);
    CHECK(parsed.chapters[0].title == "Chapter \"One\"");
    REQUIRE(parsed.resources.size() == 1);
    CHECK(parsed.resources[0].width == 640);
    REQUIRE(parsed.warnings.size() == 1);

    std::vector<BbifTocEntry> toc(1);
    toc[0].level = 1;
    toc[0].title = "Section 1";
    toc[0].href = "ch1.xhtml";
    toc[0].fragment = "sec1";
    toc[0].chapterIndex = 0;
    toc[0].blockId = 2;
    toc[0].codepointOffset = 15;
    std::vector<BbifTocEntry> tocOut;
    REQUIRE(parseBbifToc(serializeBbifToc(toc), &tocOut));
    REQUIRE(tocOut.size() == 1);
    CHECK(tocOut[0].fragment == "sec1");
    CHECK(tocOut[0].blockId == 2);
    CHECK(tocOut[0].codepointOffset == 15);

    CHECK(!parseBbifManifest("{broken", &parsed));
    CHECK(!parseBbifToc("{}", &tocOut));
}

TEST_CASE("BbifWriter reserves the plain style as id 0 so a first bold style cannot style plain blocks")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());

    // The first inline style of a book is bold (a first <b>): it must not become id 0.
    BbifStyleEntry bold;
    bold.fontWeight = 1;
    CHECK(writer.addStyle(bold) == 1);
    CHECK(writer.addStyle(BbifStyleEntry()) == 0);  // plain is de-duplicated to the reserved id
    CHECK(writer.addStyle(bold) == 1);

    REQUIRE(writer.beginChapter(0));
    BbifBlockData first;  // <p><b>Bold</b> rest</p>
    first.type = kBbifBlockParagraph;
    first.text = "Bold rest";
    BbifInlineRun run;
    run.byteOffset = 0;
    run.byteLength = 4;
    run.styleId = 1;
    first.inlineRuns.push_back(run);
    REQUIRE(writer.addBlock(first));
    BbifBlockData plain;  // flushBlock leaves styleId at its default 0
    plain.type = kBbifBlockParagraph;
    plain.text = "Plain paragraph";
    REQUIRE(writer.addBlock(plain));
    REQUIRE(writer.finish());

    BbifMemorySource contentSrc(sink.contentBin);
    BbifMemorySource indexSrc(sink.contentIdx);
    BbifReader reader;
    REQUIRE(reader.open(&contentSrc, &indexSrc, &sink.stylesBin[0], sink.stylesBin.size()));
    REQUIRE(reader.styles().size() == 2);
    CHECK(reader.styles()[0].styleId == 0);
    CHECK(reader.styles()[0].fontWeight == 0);
    CHECK(reader.styles()[1].styleId == 1);
    CHECK(reader.styles()[1].fontWeight == 1);

    BbifBlockData back;
    REQUIRE(reader.readBlock(1, &back));
    CHECK(back.text == "Plain paragraph");
    REQUIRE(back.styleId < reader.styles().size());
    CHECK(reader.styles()[back.styleId].fontWeight == 0);
    REQUIRE(reader.readBlock(0, &back));
    REQUIRE(back.inlineRuns.size() == 1);
    CHECK(reader.styles()[back.inlineRuns[0].styleId].fontWeight == 1);
}

TEST_CASE("BBIF format version is 2 in every header, the styles file and the manifest")
{
    // A literal, so a later change of the constant is a deliberate edit of this test too.
    CHECK(kBbifVersion == 2);
    BbifManifest manifest;
    CHECK(manifest.formatVersion == 2);

    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    BbifBlockData b;
    b.type = kBbifBlockParagraph;
    b.text = "x";
    REQUIRE(writer.addBlock(b));
    REQUIRE(writer.finish());
    REQUIRE(sink.stylesBin.size() >= 6);
    CHECK(bbifReadU16(&sink.stylesBin[4]) == 2);
    CHECK(bbifReadU16(&sink.contentBin[4]) == 2);
    CHECK(bbifReadU16(&sink.contentIdx[4]) == 2);
}

TEST_CASE("a second begin() cannot register the plain style twice")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    CHECK_FALSE(writer.begin());
    CHECK(writer.lastError() == kBbifWriteState);
    BbifStyleEntry bold;
    bold.fontWeight = 1;
    CHECK(writer.addStyle(bold) == 1);
}

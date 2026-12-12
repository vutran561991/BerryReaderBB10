#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifreader.h"
#include "core/syntheticbook.h"

using namespace berryreader::core;

namespace {

/** Opens the written sink and verifies every CRC; false on any failure. */
bool openAndVerify(const BbifMemorySink &sink)
{
    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    const unsigned char *styles = sink.stylesBin.empty() ? 0 : &sink.stylesBin[0];
    if (!reader.open(&content, &index, styles, sink.stylesBin.size())) {
        return false;
    }
    return reader.verifyAllIntegrity();
}

bool sameBook(const SyntheticBook &a, const SyntheticBook &b)
{
    if (a.chapters.size() != b.chapters.size() || a.totalBytes != b.totalBytes ||
        a.totalCodepoints != b.totalCodepoints) {
        return false;
    }
    for (std::size_t c = 0; c < a.chapters.size(); ++c) {
        if (a.chapters[c].size() != b.chapters[c].size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.chapters[c].size(); ++i) {
            if (a.chapters[c][i].text != b.chapters[c][i].text) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

TEST_CASE("SyntheticRng is deterministic and bounded")
{
    SyntheticRng a(7);
    SyntheticRng b(7);
    SyntheticRng c(8);
    bool differs = false;
    for (int i = 0; i < 20; ++i) {
        const unsigned long v = a.next();
        CHECK(v == b.next());
        CHECK(v <= 0xFFFFFFFFUL);
        if (v != c.next()) {
            differs = true;
        }
    }
    CHECK(differs);
    SyntheticRng r(1);
    CHECK(r.below(0) == 0);
    for (int i = 0; i < 50; ++i) {
        CHECK(r.below(5) < 5);
    }
}

TEST_CASE("sentences and paragraphs follow the requested alphabet and size")
{
    SyntheticRng rng(3);
    const std::string en = syntheticSentence(&rng, kSynthEnglish);
    CHECK_FALSE(en.empty());
    CHECK(en.substr(en.size() - 2) == ". ");
    const std::string vi = syntheticSentence(&rng, kSynthVietnamese);
    CHECK_FALSE(vi.empty());
    const std::string bidi = syntheticSentence(&rng, kSynthMixedBidi);
    CHECK_FALSE(bidi.empty());

    SyntheticRng r2(5);
    const std::string p = syntheticParagraph(&r2, kSynthEnglish, 500);
    CHECK(p.size() >= 500);
    SyntheticRng r3(5);
    CHECK(p == syntheticParagraph(&r3, kSynthEnglish, 500));
}

TEST_CASE("makePagesBook reaches the page count, is deterministic and validates arguments")
{
    SyntheticBook a;
    SyntheticBook b;
    SyntheticBook c;
    REQUIRE(makePagesBook(40, 4, 11, &a));
    REQUIRE(makePagesBook(40, 4, 11, &b));
    REQUIRE(makePagesBook(40, 4, 12, &c));
    CHECK(a.chapters.size() == 4);
    CHECK(a.pageEquivalents() >= 40);
    CHECK(a.blockCount() > 4);
    CHECK(sameBook(a, b));
    CHECK_FALSE(sameBook(a, c));

    SyntheticBook x;
    CHECK_FALSE(makePagesBook(0, 1, 1, &x));
    CHECK_FALSE(makePagesBook(10, 0, 1, &x));
    CHECK_FALSE(makePagesBook(5, 6, 1, &x));
    CHECK_FALSE(makePagesBook(kMaxSyntheticPages, kMaxBbifChapters + 1, 1, &x));
    CHECK_FALSE(makePagesBook(kMaxSyntheticPages + 1, 10, 1, &x));  // above the page cap
}

TEST_CASE("a 10,000-page equivalent book writes and verifies")
{
    SyntheticBook book;
    REQUIRE(makePagesBook(10000, 100, 42, &book));
    CHECK(book.pageEquivalents() >= 10000);
    CHECK(book.chapters.size() == 100);

    BbifMemorySink sink;
    SyntheticWriteStats stats;
    REQUIRE(writeSyntheticBook(book, &sink, &stats));
    CHECK(stats.chapters == 100);
    CHECK(stats.blocks >= book.blockCount());
    CHECK(stats.chunks > 100);
    CHECK(openAndVerify(sink));
}

TEST_CASE("huge paragraph is split with continuation blocks and round trips")
{
    SyntheticBook x;
    CHECK_FALSE(makeHugeParagraphBook(0, 1, &x));
    CHECK_FALSE(makeHugeParagraphBook(16u * 1024u * 1024u + 1u, 1, &x));

    SyntheticBook book;
    REQUIRE(makeHugeParagraphBook(200000, 9, &book));
    REQUIRE(book.chapters.size() == 1);
    CHECK(book.chapters[0].size() == 3);
    CHECK(book.chapters[0][1].text.size() >= 200000);

    BbifMemorySink sink;
    SyntheticWriteStats stats;
    REQUIRE(writeSyntheticBook(book, &sink, &stats));
    CHECK(stats.blocks > 3);  // the paragraph became several slices
    REQUIRE(openAndVerify(sink));

    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(reader.open(&content, &index, &sink.stylesBin[0], sink.stylesBin.size()));
    std::string joined;
    int continuations = 0;
    for (unsigned long id = 1; id + 1 < stats.blocks; ++id) {
        BbifBlockData block;
        REQUIRE(reader.readBlock(id, &block));
        joined += block.text;
        if ((block.flags & kBlockContinuation) != 0) {
            ++continuations;
        }
    }
    CHECK(continuations >= 1);
    CHECK(joined == book.chapters[0][1].text);
}

TEST_CASE("Vietnamese and bidi fixture holds the expected scripts")
{
    SyntheticBook book;
    makeVietnameseBidiBook(2, &book);
    REQUIRE(book.chapters.size() == 2);
    bool hebrew = false;
    bool arabic = false;
    for (std::size_t i = 0; i < book.chapters[1].size(); ++i) {
        const std::string &t = book.chapters[1][i].text;
        if (t.find("\xD7") != std::string::npos) {
            hebrew = true;
        }
        if (t.find("\xD8") != std::string::npos || t.find("\xD9") != std::string::npos) {
            arabic = true;
        }
    }
    CHECK(hebrew);
    CHECK(arabic);
    BbifMemorySink sink;
    REQUIRE(writeSyntheticBook(book, &sink, 0));
    CHECK(openAndVerify(sink));
}

TEST_CASE("chunk boundary fixture continues a paragraph in a new chunk")
{
    SyntheticBook book;
    makeChunkBoundaryBook(4, &book);
    BbifMemorySink sink;
    SyntheticWriteStats stats;
    REQUIRE(writeSyntheticBook(book, &sink, &stats));
    REQUIRE(openAndVerify(sink));

    BbifMemorySource content(sink.contentBin);
    BbifMemorySource index(sink.contentIdx);
    BbifReader reader;
    REQUIRE(reader.open(&content, &index, &sink.stylesBin[0], sink.stylesBin.size()));
    bool continuationStartsChunk = false;
    for (unsigned long id = 1; id < stats.blocks; ++id) {
        BbifIndexRecord prev;
        BbifIndexRecord rec;
        BbifBlockData block;
        REQUIRE(reader.readIndexRecord(id - 1, &prev));
        REQUIRE(reader.readIndexRecord(id, &rec));
        REQUIRE(reader.readBlock(id, &block));
        if ((block.flags & kBlockContinuation) != 0 && rec.chunkId != prev.chunkId) {
            continuationStartsChunk = true;
        }
    }
    CHECK(continuationStartsChunk);
}

TEST_CASE("image heavy fixture declares sizes and validates arguments")
{
    SyntheticBook x;
    CHECK_FALSE(makeImageHeavyBook(0, 1, &x, 0));
    CHECK_FALSE(makeImageHeavyBook(kMaxBbifResources + 1, 1, &x, 0));

    SyntheticBook book;
    std::vector<SyntheticImageSize> sizes;
    REQUIRE(makeImageHeavyBook(40, 6, &book, &sizes));
    REQUIRE(sizes.size() == 40);
    CHECK(sizes[3].width == 8000);
    CHECK(sizes[0].width >= 600);
    CHECK(sizes[0].resourceId == 0);
    SyntheticBook noSizes;
    CHECK(makeImageHeavyBook(5, 6, &noSizes, 0));
    BbifMemorySink sink;
    REQUIRE(writeSyntheticBook(book, &sink, 0));
    CHECK(openAndVerify(sink));
}

TEST_CASE("every corruption kind is detected and tiny sinks are refused")
{
    SyntheticBook book;
    REQUIRE(makePagesBook(30, 3, 1, &book));
    const SyntheticCorruption kinds[] = { kCorruptContentByte, kCorruptIndexByte,
                                          kCorruptContentMagic, kCorruptContentTruncate };
    for (std::size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        BbifMemorySink sink;
        REQUIRE(writeSyntheticBook(book, &sink, 0));
        REQUIRE(openAndVerify(sink));
        REQUIRE(corruptBbif(&sink, kinds[i]));
        CHECK_FALSE(openAndVerify(sink));
    }
    for (std::size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        BbifMemorySink empty;
        if (kinds[i] == kCorruptContentTruncate) {
            empty.contentBin.assign(1, 0);
        }
        CHECK_FALSE(corruptBbif(&empty, kinds[i]));
    }
    BbifMemorySink bad;
    CHECK_FALSE(corruptBbif(&bad, static_cast<SyntheticCorruption>(99)));
}

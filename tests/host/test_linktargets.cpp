// EPUB link fragments: every chapter link used to open the top of its chapter,
// because the walker never resolved the fragment. These tests cover the anchor table of the first
// preparation pass.
#include "doctest.h"

#include <string>
#include <vector>

#include "core/linktargets.h"

using namespace berryreader::core;

namespace {

BbifBlockData paragraph(const std::string &text)
{
    BbifBlockData b;
    b.type = kBbifBlockParagraph;
    b.text = text;
    return b;
}

/** A two-chapter book: chapter 1 holds two anchors, the second after a block split. */
bool writeBook(BbifWriteSink *sink, LinkTargets *targets, unsigned long *blocks)
{
    BbifWriter writer(sink, 1024, 1024);  // the smallest limits, so the long paragraph splits
    if (!writer.begin() || !writer.beginChapter(0) || !writer.addBlock(paragraph("link here"))) {
        return false;
    }
    std::vector<BbifWrittenAnchor> anchors;
    if (!writer.beginChapter(1)) {
        return false;
    }
    BbifBlockData first = paragraph("intro");
    first.anchors.push_back(BbifBlockAnchor("note1", 0));
    BbifBlockData longer = paragraph(std::string(1500, 'a') + " " + std::string(500, 'b'));
    longer.anchors.push_back(BbifBlockAnchor("note2", 1800));
    longer.anchors.push_back(BbifBlockAnchor("note1", 2));  // repeated id: ignored
    if (!writer.addBlock(first, &anchors) || !writer.addBlock(longer, &anchors) ||
        !writer.finish()) {
        return false;
    }
    targets->add(anchors);
    *blocks = writer.totalBlocks();
    return true;
}

} // namespace

TEST_CASE("two anchors of one chapter resolve to their own positions")
{
    BbifNullSink null;
    LinkTargets targets;
    unsigned long blocks = 0;
    REQUIRE(writeBook(&null, &targets, &blocks));
    CHECK(targets.size() == 2);

    unsigned long block1 = 0, offset1 = 0, block2 = 0, offset2 = 0;
    REQUIRE(targets.find(1, "note1", &block1, &offset1));
    REQUIRE(targets.find(1, "note2", &block2, &offset2));
    CHECK(block1 == 1);   // the first element with the id, not the repeated one
    CHECK(offset1 == 0);
    CHECK(block2 > block1 + 1);  // the anchor sits in a later piece of the split paragraph
    CHECK(offset2 < 1024);
    CHECK(targets.find(1, "note1", 0, 0));
    CHECK_FALSE(targets.find(0, "note1", 0, 0));  // ids are per chapter
    CHECK_FALSE(targets.find(1, "none", 0, 0));
}

TEST_CASE("the dry pass gives the block ids of the real pass")
{
    BbifNullSink null;
    BbifMemorySink memory;
    LinkTargets dry, real;
    unsigned long dryBlocks = 0, realBlocks = 0;
    REQUIRE(writeBook(&null, &dry, &dryBlocks));
    REQUIRE(writeBook(&memory, &real, &realBlocks));
    CHECK(dryBlocks == realBlocks);
    unsigned long a = 0, ao = 0, b = 0, bo = 0;
    REQUIRE(dry.find(1, "note2", &a, &ao));
    REQUIRE(real.find(1, "note2", &b, &bo));
    CHECK(a == b);
    CHECK(ao == bo);
}

TEST_CASE("a link run points at the anchor, or at the top of its chapter")
{
    BbifNullSink null;
    LinkTargets targets;
    unsigned long blocks = 0;
    REQUIRE(writeBook(&null, &targets, &blocks));

    BbifInlineRun run;
    setLinkTarget(1, "note2", &targets, &run);
    CHECK(run.targetChapterIndex == 1);
    CHECK(run.targetBlockId != kBbifNoBlock);

    setLinkTarget(1, "missing", &targets, &run);
    CHECK(run.targetChapterIndex == 1);
    CHECK(run.targetBlockId == kBbifNoBlock);
    CHECK(run.targetCodepointOffset == 0);

    setLinkTarget(1, "", &targets, &run);
    CHECK(run.targetBlockId == kBbifNoBlock);
    setLinkTarget(1, "bad id\"", &targets, &run);
    CHECK(run.targetBlockId == kBbifNoBlock);
    setLinkTarget(1, "note1", 0, &run);  // the first pass has no table yet
    CHECK(run.targetBlockId == kBbifNoBlock);
    setLinkTarget(1, "note1", &targets, 0);  // nothing to fill: no crash
}

TEST_CASE("only places inside the book are links")
{
    std::string path, fragment;
    REQUIRE(splitBookLink("OEBPS/text/a.xhtml", "#note1", &path, &fragment));
    CHECK(path == "OEBPS/text/a.xhtml");
    CHECK(fragment == "note1");
    REQUIRE(splitBookLink("OEBPS/text/a.xhtml", "b.xhtml#n%32", &path, &fragment));
    CHECK(path == "OEBPS/text/b.xhtml");
    CHECK(fragment == "n2");
    REQUIRE(splitBookLink("OEBPS/text/a.xhtml", "../b.xhtml", &path, &fragment));
    CHECK(path == "OEBPS/b.xhtml");
    CHECK(fragment.empty());

    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "http://example.com/x#y", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "mailto:a@example.com", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "//example.com/x", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "/etc/passwd", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "../../b.xhtml#y", &path, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "b.xhtml", 0, &fragment));
    CHECK_FALSE(splitBookLink("OEBPS/a.xhtml", "b.xhtml", &path, 0));
}

TEST_CASE("the table is bounded")
{
    std::vector<BbifWrittenAnchor> many(kMaxLinkTargets + 10);
    for (std::size_t i = 0; i < many.size(); ++i) {
        many[i].chapterIndex = static_cast<unsigned long>(i);
        many[i].id = "a";
    }
    LinkTargets targets;
    targets.add(many);
    CHECK(targets.size() == kMaxLinkTargets);
    unsigned char header[kBbifIndexHeaderBytes] = {0};
    BbifNullSink null;
    CHECK(null.writeContent(header, 1));
    CHECK(null.writeContentHeaderAtStart(header));
    CHECK(null.writeIndex(header, 1));
    CHECK(null.writeIndexHeaderAtStart(header));
    CHECK(null.writeStyles(header, 1));
}

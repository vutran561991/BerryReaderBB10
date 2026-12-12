#include "doctest.h"

#include <string>
#include <vector>

#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/importpolicy.h"
#include "core/textshaping.h"

using namespace berryreader::core;

namespace {

BbifBlockSlice makeSlice(unsigned long blockId, unsigned long cumCp, const std::string &text)
{
    BbifBlockSlice s;
    s.blockId = blockId;
    s.cumCodepoints = cumCp;
    s.codepointCount = static_cast<unsigned long>(codepointCount(text));
    s.text = text;
    return s;
}

} // namespace

TEST_CASE("makeBbifAnchor cleans control characters and preserves UTF-8 boundaries")
{
    const std::string longViet =
        "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t c\xC3\xB3 d\xE1\xBA\xA5u thanh v\xC3\xA0 m\xC5\xA9 "
        "r\xE1\xBA\xA5t d\xC3\xA0i \xC4\x91\xE1\xBB\x83 c\xE1\xBA\xAFt";
    const BbifAnchor a = makeBbifAnchor("g1-abc\n1", "ch1.xhtml\t", -3, 7, 12, longViet, "hash123");
    CHECK(a.generation == "g1-abc 1");
    CHECK(a.chapterHref == "ch1.xhtml ");
    CHECK(a.spineIndex == 0);
    CHECK(a.blockId == 7);
    CHECK(a.codepointOffset == 12);
    CHECK(a.offsetUnit == kOffsetUnitCodepoint);
    CHECK(a.snippet.size() <= kAnchorSnippetMax);
    // Must remain valid UTF-8 with no trailing U+FFFD replacement on truncation.
    std::size_t pos = 0;
    unsigned long cp = 0;
    while (decodeUtf8(a.snippet, &pos, &cp)) {
        CHECK(cp != kReplacementCharacter);
    }
}

TEST_CASE("resolveTocFragment resolves matching chapter and fragment")
{
    std::vector<BbifFragmentTarget> targets;
    targets.push_back(BbifFragmentTarget("ch1.xhtml", "intro", 1, 0));
    targets.push_back(BbifFragmentTarget("ch2.xhtml", "sec-2", 14, 9));

    unsigned long blk = 0;
    unsigned long cp = 0;
    REQUIRE(resolveTocFragment(targets, "ch2.xhtml", "sec-2", &blk, &cp));
    CHECK(blk == 14);
    CHECK(cp == 9);
    CHECK(!resolveTocFragment(targets, "ch2.xhtml", "missing", &blk, &cp));
    CHECK(!resolveTocFragment(targets, "ch1.xhtml", "", &blk, &cp));

    std::vector<BbifTocEntry> toc(1);
    toc[0].href = "ch1.xhtml";
    toc[0].fragment = "heading";
    toc[0].blockId = 3;
    toc[0].codepointOffset = 5;
    REQUIRE(resolveTocFragment(toc, "ch1.xhtml", "heading", &blk, &cp));
    CHECK(blk == 3);
    CHECK(cp == 5);
}

TEST_CASE("remapLegacyAnchor matches snippet across normalized whitespace and repeated phrases")
{
    std::vector<std::string> hrefs;
    hrefs.push_back("part-0001");
    hrefs.push_back("part-0002");

    std::vector<BbifBlockSlice> blocks;
    const std::string t0 = "Xin ch\xC3\xA0o!   \xC4\x90\xC3\xA2y l\xC3\xA0   v\xC4\x83n b\xE1\xBA\xA3n.";
    const std::string t1 = "C\xC3\xA2u l\xE1\xBA\xB7p l\xE1\xBA\xA1i trong ch\xC6\xB0\xC6\xA1ng.";
    const std::string t2 = "M\xE1\xBB\x9F \xC4\x91\xE1\xBA\xA7u kh\xC3\xA1" "c. C\xC3\xA2u l\xE1\xBA\xB7p l\xE1\xBA\xA1i trong ch\xC6\xB0\xC6\xA1ng.";
    blocks.push_back(makeSlice(10, 0, t0));
    blocks.push_back(makeSlice(11, blocks[0].codepointCount, t1));
    blocks.push_back(makeSlice(12, blocks[0].codepointCount + blocks[1].codepointCount, t2));

    // Normalized snippet match at block 10 despite whitespace differences.
    Anchor leg1 = makeAnchor("part-0001", 0, 10, "\xC4\x90\xC3\xA2y l\xC3\xA0 v\xC4\x83n b\xE1\xBA\xA3n", "v1");
    const BbifRemapResult r1 = remapLegacyAnchorFromSlices(leg1, "g1-1", hrefs, blocks, "h1");
    REQUIRE(r1.ok);
    CHECK(r1.matchedBySnippet);
    CHECK(r1.matchedChapterIndex == 0);
    CHECK(r1.anchor.chapterHref == "part-0001");
    CHECK(r1.anchor.blockId == 10);
    // "Xin chào!   " = 12 code points before "Đây"
    CHECK(r1.anchor.codepointOffset == 12);

    // Repeated phrase: legacy charOffset near the second occurrence picks block 12.
    Anchor leg2 = makeAnchor("part-0001", 0, 75, "C\xC3\xA2u l\xE1\xBA\xB7p l\xE1\xBA\xA1i", "v1");
    const BbifRemapResult r2 = remapLegacyAnchorFromSlices(leg2, "g1-1", hrefs, blocks, "h1", 90);
    REQUIRE(r2.ok);
    CHECK(r2.matchedBySnippet);
    CHECK(r2.anchor.blockId == 12);
    CHECK(r2.anchor.codepointOffset == 13);
}

TEST_CASE("remapLegacyAnchor falls back proportionally for MOBI 6 chunked blocks and missing snippets")
{
    std::vector<std::string> hrefs;
    hrefs.push_back("part00000.html");

    std::vector<BbifBlockSlice> blocks;
    blocks.push_back(makeSlice(0, 0, std::string(100, 'a')));
    blocks.push_back(makeSlice(1, 100, std::string(100, 'b')));
    blocks.push_back(makeSlice(2, 200, std::string(100, 'c')));

    // Empty snippet, halfway through 600 legacy chars -> ~150 BBIF code points -> block 1 offset 50.
    Anchor leg = makeAnchor("part00000.html", 0, 300, "", "v1");
    const BbifRemapResult r = remapLegacyAnchorFromSlices(leg, "g1-mobi", hrefs, blocks, "hm", 600);
    REQUIRE(r.ok);
    CHECK(!r.matchedBySnippet);
    CHECK(r.anchor.blockId == 1);
    CHECK(r.anchor.codepointOffset == 50);
    CHECK(r.anchor.offsetUnit == kOffsetUnitCodepoint);

    // Out-of-range offset clamps safely to end of last block.
    Anchor far = makeAnchor("missing.xhtml", 99, 99999, "not found", "v1");
    const BbifRemapResult rFar = remapLegacyAnchorFromSlices(far, "g1-mobi", hrefs, blocks, "hm", 600);
    REQUIRE(rFar.ok);
    CHECK(!rFar.matchedBySnippet);
    CHECK(rFar.anchor.blockId == 2);
    CHECK(rFar.anchor.codepointOffset == 100);
}

TEST_CASE("importpolicy BBIF paths reject invalid book IDs and traversal generation IDs")
{
    const std::string validId = "00000000-0000-4000-8000-000000000042";
    CHECK(isValidGenerationId("g1-abcdef0123456789"));
    CHECK(isValidGenerationId("gen_2"));
    CHECK(!isValidGenerationId(""));
    CHECK(!isValidGenerationId("."));
    CHECK(!isValidGenerationId(".."));
    CHECK(!isValidGenerationId("../evil"));
    CHECK(!isValidGenerationId("g1/sub"));
    CHECK(!isValidGenerationId("g1 bad"));
    CHECK(!isValidGenerationId(std::string(65, 'a')));

    CHECK(optimizedFolderPath(validId) == "library/" + validId + "/optimized");
    CHECK(optimizedGenerationPath(validId, "g1-1") == "library/" + validId + "/optimized/g1-1");
    CHECK(layoutCacheFolderPath(validId) == "library/" + validId + "/cache/layout");
    CHECK(bbifStagingFolderPath(validId) == "tmp/bbif-" + validId);

    CHECK(optimizedFolderPath("bad-id").empty());
    CHECK(optimizedGenerationPath(validId, "../bad").empty());
    CHECK(layoutCacheFolderPath("bad-id").empty());
    CHECK(bbifStagingFolderPath("bad-id").empty());
}

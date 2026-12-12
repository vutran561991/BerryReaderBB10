#include "doctest.h"

#include <string>
#include <vector>

#include "core/readingplan.h"

using namespace berryreader::core;

namespace {

std::vector<std::string> spine()
{
    std::vector<std::string> hrefs;
    hrefs.push_back("OEBPS/a.xhtml");
    hrefs.push_back("OEBPS/b.xhtml");
    hrefs.push_back("OEBPS/c.xhtml");
    return hrefs;
}

} // namespace

TEST_CASE("the save delay is two seconds and the end offset is the anchor maximum")
{
    CHECK(kPositionSaveDelayMs == 2000);
    CHECK(kReadingOffsetEnd == kAnchorMaxOffset);
}

TEST_CASE("resolveChapterIndex prefers the href over the spine index")
{
    // The href says chapter 2 even though the stored index says 0 (spine order changed).
    CHECK(resolveChapterIndex(spine(), "OEBPS/c.xhtml", 0) == 2);
    CHECK(resolveChapterIndex(spine(), "OEBPS/a.xhtml", 2) == 0);
}

TEST_CASE("resolveChapterIndex falls back to the spine index, then to the first chapter")
{
    CHECK(resolveChapterIndex(spine(), "OEBPS/gone.xhtml", 1) == 1);
    CHECK(resolveChapterIndex(spine(), "", 2) == 2);
    CHECK(resolveChapterIndex(spine(), "OEBPS/gone.xhtml", 3) == 0);   // one past the end
    CHECK(resolveChapterIndex(spine(), "OEBPS/gone.xhtml", -1) == 0);
    CHECK(resolveChapterIndex(spine(), "", 0) == 0);                   // no stored position
}

TEST_CASE("resolveChapterIndex reports a book without chapters")
{
    const std::vector<std::string> none;
    CHECK(resolveChapterIndex(none, "OEBPS/a.xhtml", 0) == -1);
    CHECK(resolveChapterIndex(none, "", 0) == -1);
}

TEST_CASE("adjacentChapter moves one chapter in either direction")
{
    CHECK(adjacentChapter(1, 3, 1) == 2);
    CHECK(adjacentChapter(1, 3, -1) == 0);
    CHECK(adjacentChapter(0, 3, 5) == 1);   // any positive direction is forwards
    CHECK(adjacentChapter(2, 3, -7) == 1);  // any negative direction is backwards
}

TEST_CASE("adjacentChapter stops at the ends of the book")
{
    CHECK(adjacentChapter(0, 3, -1) == -1);
    CHECK(adjacentChapter(2, 3, 1) == -1);
    CHECK(adjacentChapter(0, 1, 1) == -1);
    CHECK(adjacentChapter(0, 1, -1) == -1);
}

TEST_CASE("adjacentChapter refuses a current chapter that does not exist")
{
    CHECK(adjacentChapter(-1, 3, 1) == -1);
    CHECK(adjacentChapter(3, 3, -1) == -1);
    CHECK(adjacentChapter(0, 0, 1) == -1);
}

TEST_CASE("readingErrorForOpenFail maps each fixed reason to its own error")
{
    CHECK(readingErrorForOpenFail("no readable chapter") == kReadingNoReadableText);
    CHECK(readingErrorForOpenFail("layout failed") == kReadingLayoutFailed);
    CHECK(readingErrorForOpenFail("file damaged") == kReadingChapterUnreadable);
}

TEST_CASE("readingErrorForOpenFail treats an unknown or empty reason as damage")
{
    CHECK(readingErrorForOpenFail("") == kReadingChapterUnreadable);
    CHECK(readingErrorForOpenFail("cannot read chunk 3") == kReadingChapterUnreadable);
}

TEST_CASE("readingErrorForPrepFail separates a missing original, a book without text and damage")
{
    CHECK(readingErrorForPrepFail(kImportErrorNoOriginal, kParseOk) == kReadingFilesMissing);
    CHECK(readingErrorForPrepFail(kImportErrorNoOriginal, kParseErrorNoContent) ==
          kReadingFilesMissing);
    CHECK(readingErrorForPrepFail(kImportErrorInvalidBook, kParseErrorNoContent) ==
          kReadingNoReadableText);
    CHECK_FALSE(readingErrorOffersRebuild(
        readingErrorForPrepFail(kImportErrorInvalidBook, kParseErrorNoContent)));
    CHECK(readingErrorForPrepFail(kImportErrorInvalidBook, kParseErrorInvalid) ==
          kReadingChapterUnreadable);
    CHECK(readingErrorForPrepFail(kImportErrorTooLarge, kParseErrorTooLarge) ==
          kReadingChapterUnreadable);
    CHECK(readingErrorForPrepFail(kImportErrorNone, kParseOk) == kReadingChapterUnreadable);
}

TEST_CASE("readingErrorOffersRebuild is false only where a rebuild gives the same content or has no original")
{
    CHECK_FALSE(readingErrorOffersRebuild(kReadingLayoutFailed));
    CHECK_FALSE(readingErrorOffersRebuild(kReadingNoReadableText));
    CHECK_FALSE(readingErrorOffersRebuild(kReadingFilesMissing));
    CHECK(readingErrorOffersRebuild(kReadingChapterUnreadable));
    CHECK(readingErrorOffersRebuild(kReadingNotReady));
    CHECK(readingErrorOffersRebuild(kReadingNoChapters));
    CHECK(readingErrorOffersRebuild(kReadingNoSuchBook));
    CHECK(readingErrorOffersRebuild(kReadingDatabase));
    CHECK(readingErrorOffersRebuild(kReadingOk));
}

TEST_CASE("readingErrorForRefusal: only READY, available and built opens")
{
    CHECK(readingErrorForRefusal(kBookReady, true, true) == kReadingOk);
    CHECK(readingErrorForRefusal(kBookReady, true, false) == kReadingNotReady);
    CHECK(readingErrorForRefusal(kBookQueued, true, true) == kReadingBuilding);
    CHECK(readingErrorForRefusal(kBookProcessing, true, false) == kReadingBuilding);
    CHECK(readingErrorForRefusal(kBookPaused, true, true) == kReadingBuilding);
    CHECK(readingErrorForRefusal(kBookFailed, true, true) == kReadingBuildFailed);
}

TEST_CASE("readingErrorForRefusal: an unavailable file wins over every state")
{
    const BookState states[] = { kBookQueued, kBookProcessing, kBookReady, kBookPaused, kBookFailed };
    for (int i = 0; i < 5; ++i) {
        CHECK(readingErrorForRefusal(states[i], false, true) == kReadingUnavailable);
        CHECK(readingErrorForRefusal(states[i], false, false) == kReadingUnavailable);
    }
}

TEST_CASE("the queue refusals never offer a rebuild from the reader")
{
    CHECK_FALSE(readingErrorOffersRebuild(kReadingBuilding));
    CHECK_FALSE(readingErrorOffersRebuild(kReadingBuildFailed));
    CHECK_FALSE(readingErrorOffersRebuild(kReadingUnavailable));
    CHECK(readingErrorOffersRebuild(kReadingNotReady));
}

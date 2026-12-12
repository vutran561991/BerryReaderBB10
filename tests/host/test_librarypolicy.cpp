#include "doctest.h"

#include <string>
#include <vector>

#include "core/librarypolicy.h"

using namespace berryreader::core;

namespace {

std::vector<std::string> ids(const char *a, const char *b = 0, const char *c = 0, const char *d = 0)
{
    std::vector<std::string> list;
    const char *all[] = { a, b, c, d };
    for (int i = 0; i < 4; ++i) {
        if (all[i]) {
            list.push_back(all[i]);
        }
    }
    return list;
}

} // namespace

TEST_CASE("sort names round-trip and unknown names fall back to recent")
{
    CHECK(std::string(librarySortName(kSortRecent)) == "recent");
    CHECK(std::string(librarySortName(kSortTitle)) == "title");
    CHECK(std::string(librarySortName(kSortAdded)) == "added");
    CHECK(parseLibrarySort("recent") == kSortRecent);
    CHECK(parseLibrarySort("title") == kSortTitle);
    CHECK(parseLibrarySort("added") == kSortAdded);
    CHECK(parseLibrarySort("") == kSortRecent);
    CHECK(parseLibrarySort("author; DROP TABLE books") == kSortRecent);
}

TEST_CASE("view names round-trip and unknown names fall back to the grid")
{
    CHECK(std::string(libraryViewName(kViewGrid)) == "grid");
    CHECK(std::string(libraryViewName(kViewList)) == "list");
    CHECK(parseLibraryView("list") == kViewList);
    CHECK(parseLibraryView("grid") == kViewGrid);
    CHECK(parseLibraryView("") == kViewGrid);
    CHECK(parseLibraryView("tiles") == kViewGrid);
}

TEST_CASE("the stored keys and the grid size are the documented ones")
{
    CHECK(std::string(kPrefLibraryView) == "library.view");
    CHECK(std::string(kPrefLibrarySort) == "library.sort");
    CHECK(kLibraryGridMinColumns == 3);
}

TEST_CASE("libraryGridColumns follows the list width, clamped to 3..6")
{
    CHECK(libraryGridColumns(0) == 3);
    CHECK(libraryGridColumns(-5) == 3);
    CHECK(libraryGridColumns(360) == 3);
    CHECK(libraryGridColumns(720) == 3);
    CHECK(libraryGridColumns(768) == 3);
    CHECK(libraryGridColumns(1000) == 3);
    CHECK(libraryGridColumns(1280) == 4);
    CHECK(libraryGridColumns(1440) == 5);
    CHECK(libraryGridColumns(2000) == 6);
    CHECK(libraryGridColumns(100000) == 6);
}

TEST_CASE("libraryGridColumns is monotonic non-decreasing and stays in range")
{
    int previous = 0;
    for (int w = -10; w <= 3000; ++w) {
        const int cols = libraryGridColumns(w);
        CHECK(cols >= kLibraryGridMinColumns);
        CHECK(cols <= kLibraryGridMaxColumns);
        CHECK(cols >= previous);
        previous = cols;
    }
}

TEST_CASE("normaliseSearch trims white space and keeps inner spaces")
{
    CHECK(normaliseSearch("") == "");
    CHECK(normaliseSearch("   \t\r\n ") == "");
    CHECK(normaliseSearch("  hello world \n") == "hello world");
    CHECK(normaliseSearch("abc") == "abc");
}

TEST_CASE("normaliseSearch cuts long text at a character boundary")
{
    CHECK(normaliseSearch(std::string(300, 'a')) == std::string(100, 'a'));
    // 99 ASCII bytes and then a two-byte character: the cut at 100 would split it.
    const std::string text = std::string(99, 'a') + "\xC4\x91" + "tail";
    CHECK(normaliseSearch(text) == std::string(99, 'a'));
    // A cut that lands on a character start keeps everything before it.
    CHECK(normaliseSearch(std::string(100, 'a') + "\xC4\x91") == std::string(100, 'a'));
}

TEST_CASE("searchLikePattern escapes the LIKE wildcards")
{
    CHECK(searchLikePattern("") == "");
    CHECK(searchLikePattern("war") == "%war%");
    CHECK(searchLikePattern("100%") == "%100\\%%");
    CHECK(searchLikePattern("a_b") == "%a\\_b%");
    CHECK(searchLikePattern("c:\\x") == "%c:\\\\x%");
    CHECK(searchLikePattern("it's") == "%it's%");   // quotes are bound as a value, never joined into SQL
}

TEST_CASE("readingPercent counts the chapters before plus the offset")
{
    CHECK(readingPercent(1000, 0, 100, 0) == 0);
    CHECK(readingPercent(1000, 500, 100, 50) == 55);
    CHECK(readingPercent(1000, 900, 100, 100) == 100);
    CHECK(readingPercent(3, 0, 3, 1) == 33);
}

TEST_CASE("readingPercent is bounded and tolerates bad values")
{
    CHECK(readingPercent(0, 0, 0, 0) == -1);
    CHECK(readingPercent(-5, 0, 0, 0) == -1);
    CHECK(readingPercent(1000, 0, 100, 1000000) == 10);      // an offset past the chapter end
    CHECK(readingPercent(1000, 900, 100, 1000000) == 100);
    CHECK(readingPercent(1000, -50, -10, -3) == 0);          // negative inputs count as zero
    CHECK(readingPercent(1000, 2000, 100, 100) == 100);      // counts larger than the total
}

TEST_CASE("the library shows the percent the reader stored for a native position (OBS-5)")
{
    CHECK(libraryReadingPercent(true, 96, 95) == 96);        // reader footer wins over the estimate
    CHECK(libraryReadingPercent(true, 0, 3) == 3);           // never stored yet: the estimate
    CHECK(libraryReadingPercent(true, 0, -1) == -1);
    CHECK(libraryReadingPercent(false, 96, 95) == 95);       // no BBIF anchor: the estimate
    CHECK(libraryReadingPercent(true, 250, 95) == 100);      // a damaged value is bounded
}

TEST_CASE("classifyLibraryChange tells an equal list, one removal and a reset apart")
{
    int row = -7;
    CHECK(classifyLibraryChange(ids("a", "b"), ids("a", "b"), &row) == kChangeNone);
    CHECK(classifyLibraryChange(std::vector<std::string>(), std::vector<std::string>(), 0) == kChangeNone);

    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("b", "c"), &row) == kChangeRemoved);
    CHECK(row == 0);
    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("a", "c"), &row) == kChangeRemoved);
    CHECK(row == 1);
    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("a", "b"), &row) == kChangeRemoved);
    CHECK(row == 2);
    CHECK(classifyLibraryChange(ids("a"), std::vector<std::string>(), &row) == kChangeRemoved);
    CHECK(row == 0);
    CHECK(classifyLibraryChange(ids("a", "b"), ids("b"), 0) == kChangeRemoved);   // row may be null
}

TEST_CASE("classifyLibraryChange resets for every other difference")
{
    CHECK(classifyLibraryChange(ids("a", "b"), ids("b", "a"), 0) == kChangeReset);          // reordered
    CHECK(classifyLibraryChange(ids("a"), ids("a", "b"), 0) == kChangeReset);               // a book was added
    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("a", "x"), 0) == kChangeReset);     // one fewer but not the same
    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("c", "b"), 0) == kChangeReset);
    CHECK(classifyLibraryChange(ids("a", "b", "c", "d"), ids("a"), 0) == kChangeReset);     // several removed
    CHECK(classifyLibraryChange(ids("a", "b"), ids("x", "y"), 0) == kChangeReset);
}

// Display state, filter, counts and the progress throttle.

TEST_CASE("the display state follows the stored state and a missing file wins")
{
    CHECK(libraryDisplayState("READY", true) == kDisplayReady);
    CHECK(libraryDisplayState("QUEUED", true) == kDisplayQueued);
    CHECK(libraryDisplayState("PROCESSING", true) == kDisplayProcessing);
    CHECK(libraryDisplayState("PAUSED", true) == kDisplayPaused);
    CHECK(libraryDisplayState("FAILED", true) == kDisplayFailed);
    // Not available beats every state, including READY.
    CHECK(libraryDisplayState("READY", false) == kDisplayNotAvailable);
    CHECK(libraryDisplayState("PROCESSING", false) == kDisplayNotAvailable);
    CHECK(libraryDisplayState("FAILED", false) == kDisplayNotAvailable);
    // An unknown stored name is the safe choice: failed, never ready.
    CHECK(libraryDisplayState("", true) == kDisplayFailed);
    CHECK(libraryDisplayState("ready", true) == kDisplayFailed);
}

TEST_CASE("only the ready state is drawn normally and only processing shows a spinner")
{
    const DisplayState all[] = { kDisplayReady, kDisplayQueued, kDisplayProcessing, kDisplayPaused,
                                 kDisplayFailed, kDisplayNotAvailable };
    for (int i = 0; i < 6; ++i) {
        CHECK(libraryDisplayIsGrey(all[i]) == (all[i] != kDisplayReady));
        CHECK(libraryDisplayHasSpinner(all[i]) == (all[i] == kDisplayProcessing));
    }
    CHECK(std::string(libraryDisplayName(kDisplayReady)) == "ready");
    CHECK(std::string(libraryDisplayName(kDisplayQueued)) == "queued");
    CHECK(std::string(libraryDisplayName(kDisplayProcessing)) == "processing");
    CHECK(std::string(libraryDisplayName(kDisplayPaused)) == "paused");
    CHECK(std::string(libraryDisplayName(kDisplayFailed)) == "failed");
    CHECK(std::string(libraryDisplayName(kDisplayNotAvailable)) == "unavailable");
}

TEST_CASE("filter names round-trip and an unknown name shows everything")
{
    const LibraryFilter filters[] = { kFilterAll, kFilterReady, kFilterProcessing, kFilterUnavailable };
    const char *names[] = { "all", "ready", "processing", "unavailable" };
    for (int i = 0; i < 4; ++i) {
        CHECK(std::string(libraryFilterName(filters[i])) == names[i]);
        CHECK(parseLibraryFilter(libraryFilterName(filters[i])) == filters[i]);
    }
    CHECK(parseLibraryFilter("") == kFilterAll);
    CHECK(parseLibraryFilter("READY") == kFilterAll);
    // Removed names (revision a seven filters) show everything.
    CHECK(parseLibraryFilter("notready") == kFilterAll);
    CHECK(parseLibraryFilter("queued") == kFilterAll);
    CHECK(parseLibraryFilter("paused") == kFilterAll);
    CHECK(parseLibraryFilter("failed") == kFilterAll);
    CHECK(parseLibraryFilter("x' OR 1=1") == kFilterAll);
}

TEST_CASE("the filters sort every display state into exactly the intended groups")
{
    const DisplayState all[] = { kDisplayReady, kDisplayQueued, kDisplayProcessing, kDisplayPaused,
                                 kDisplayFailed, kDisplayNotAvailable };
    // Expected matrix: ready only ready; processing = queued, processing, paused, failed;
    // unavailable only not-available; all everything.
    for (int i = 0; i < 6; ++i) {
        const bool isReady = all[i] == kDisplayReady;
        const bool isUnavailable = all[i] == kDisplayNotAvailable;
        CHECK(libraryFilterMatches(kFilterAll, all[i]));
        CHECK(libraryFilterMatches(kFilterReady, all[i]) == isReady);
        CHECK(libraryFilterMatches(kFilterProcessing, all[i]) == (!isReady && !isUnavailable));
        CHECK(libraryFilterMatches(kFilterUnavailable, all[i]) == isUnavailable);
    }
}

TEST_CASE("the state counts add up and treat an unknown state as failed")
{
    LibraryCounts counts;
    CHECK(counts.total() == 0);
    CHECK(counts.pending() == 0);
    addLibraryCount(&counts, "READY", 3);
    addLibraryCount(&counts, "PROCESSING", 1);
    addLibraryCount(&counts, "QUEUED", 6);
    addLibraryCount(&counts, "PAUSED", 2);
    addLibraryCount(&counts, "FAILED", 1);
    addLibraryCount(&counts, "garbage", 2);
    addLibraryCount(&counts, "READY", 0);    // ignored
    addLibraryCount(&counts, "READY", -4);   // ignored
    addLibraryCount(0, "READY", 1);          // no counter: no crash
    CHECK(counts.ready == 3);
    CHECK(counts.queued == 6);
    CHECK(counts.processing == 1);
    CHECK(counts.paused == 2);
    CHECK(counts.failed == 3);
    CHECK(counts.total() == 15);
    CHECK(counts.pending() == 9);
}

TEST_CASE("a state change keeps the same ids so the list updates single rows")
{
    // The states are not part of the ids: a book going from QUEUED to READY is an item update.
    CHECK(classifyLibraryChange(ids("a", "b", "c"), ids("a", "b", "c"), 0) == kChangeNone);
}

TEST_CASE("progress is published at most about three times a second, with the edges always sent")
{
    CHECK(kProgressMinIntervalMs >= 250);   // 2 to 4 Hz: 250 to 500 ms between sends
    CHECK(kProgressMinIntervalMs <= 500);
    // An unchanged percent is never sent.
    CHECK_FALSE(shouldPublishProgress(40, 40, 10000, kProgressMinIntervalMs));
    // Inside the interval: held back. At or after it: sent.
    CHECK_FALSE(shouldPublishProgress(40, 41, 100, kProgressMinIntervalMs));
    CHECK_FALSE(shouldPublishProgress(40, 41, kProgressMinIntervalMs - 1, kProgressMinIntervalMs));
    CHECK(shouldPublishProgress(40, 41, kProgressMinIntervalMs, kProgressMinIntervalMs));
    CHECK(shouldPublishProgress(40, 55, 5000, kProgressMinIntervalMs));
    // The start and the end of a build are always sent, even inside the interval.
    CHECK(shouldPublishProgress(40, 100, 1, kProgressMinIntervalMs));
    CHECK(shouldPublishProgress(40, 0, 1, kProgressMinIntervalMs));
    // The first value of a book (nothing sent before) is sent at once.
    CHECK(shouldPublishProgress(-1, 7, 0, kProgressMinIntervalMs));
    // A clock that went backwards must not freeze the display.
    CHECK(shouldPublishProgress(40, 41, -5, kProgressMinIntervalMs));
    // Out-of-range values are clamped: 250 counts as 100, -3 as 0.
    CHECK(shouldPublishProgress(40, 250, 1, kProgressMinIntervalMs));
    CHECK_FALSE(shouldPublishProgress(100, 250, 99999, kProgressMinIntervalMs));
    CHECK_FALSE(shouldPublishProgress(0, -3, 99999, kProgressMinIntervalMs));
}

TEST_CASE("the corner tag is New, a percent or Finished for a ready book and none otherwise")
{
    const int progresses[] = { -1, 0, 1, 99, 100, 101 };
    const LibraryCornerTag expected[] = { kCornerNew, kCornerNew, kCornerPercent, kCornerPercent,
                                          kCornerFinished, kCornerFinished };
    for (int i = 0; i < 6; ++i) {
        CHECK(libraryCornerTag(kDisplayReady, progresses[i]) == expected[i]);
    }
    const DisplayState others[] = { kDisplayQueued, kDisplayProcessing, kDisplayPaused, kDisplayFailed,
                                    kDisplayNotAvailable };
    for (int d = 0; d < 5; ++d) {
        for (int i = 0; i < 6; ++i) {
            CHECK(libraryCornerTag(others[d], progresses[i]) == kCornerNone);
        }
    }
}

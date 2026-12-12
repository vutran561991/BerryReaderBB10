#include "librarypolicy.h"

namespace berryreader {
namespace core {

const char *const kPrefLibraryView = "library.view";
const char *const kPrefLibrarySort = "library.sort";

const char *librarySortName(LibrarySort sort)
{
    switch (sort) {
    case kSortRecent: return "recent";
    case kSortTitle: return "title";
    case kSortAdded: return "added";
    }
    return "recent";
}

LibrarySort parseLibrarySort(const std::string &name)
{
    if (name == "title") {
        return kSortTitle;
    }
    if (name == "added") {
        return kSortAdded;
    }
    return kSortRecent;
}

const char *libraryViewName(LibraryView view)
{
    return view == kViewList ? "list" : "grid";
}

LibraryView parseLibraryView(const std::string &name)
{
    return name == "list" ? kViewList : kViewGrid;
}

int libraryGridColumns(int widthPx)
{
    if (widthPx <= 0) {
        return kLibraryGridMinColumns;
    }
    // Integer round-half-up of widthPx / target, without floating point.
    int cols = (widthPx + kLibraryGridTargetCellPx / 2) / kLibraryGridTargetCellPx;
    if (cols < kLibraryGridMinColumns) {
        cols = kLibraryGridMinColumns;
    }
    if (cols > kLibraryGridMaxColumns) {
        cols = kLibraryGridMaxColumns;
    }
    return cols;
}

namespace {

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

} // namespace

std::string normaliseSearch(const std::string &text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    if (end - begin > static_cast<std::size_t>(kMaxSearchBytes)) {
        end = begin + static_cast<std::size_t>(kMaxSearchBytes);
        // Back off from a UTF-8 continuation byte (10xxxxxx) to the start of its character.
        while (end > begin && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            --end;
        }
    }
    return text.substr(begin, end - begin);
}

std::string searchLikePattern(const std::string &text)
{
    if (text.empty()) {
        return std::string();
    }
    std::string pattern = "%";
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '%' || c == '_' || c == '\\') {
            pattern += '\\';
        }
        pattern += c;
    }
    pattern += '%';
    return pattern;
}

int readingPercent(long long totalChars, long long charsBefore, long long chapterChars,
                   long long offset)
{
    if (totalChars <= 0) {
        return -1;
    }
    if (charsBefore < 0) {
        charsBefore = 0;
    }
    if (chapterChars < 0) {
        chapterChars = 0;
    }
    if (offset < 0) {
        offset = 0;
    }
    if (offset > chapterChars) {
        offset = chapterChars;
    }
    long long position = charsBefore + offset;
    if (position > totalChars) {
        position = totalChars;
    }
    return static_cast<int>(position * 100 / totalChars);
}

int libraryReadingPercent(bool hasNativePosition, int storedPercent, int estimatedPercent)
{
    // 0 is also the column default, so it cannot tell "at the start" from "never stored": the
    // estimate answers then, and it is 0 too at the start.
    if (hasNativePosition && storedPercent > 0) {
        return storedPercent > 100 ? 100 : storedPercent;
    }
    return estimatedPercent;
}

LibraryChange classifyLibraryChange(const std::vector<std::string> &oldIds,
                                    const std::vector<std::string> &newIds, int *row)
{
    if (oldIds == newIds) {
        return kChangeNone;
    }
    if (oldIds.size() != newIds.size() + 1) {
        return kChangeReset;
    }
    // One book fewer: find the first place where the lists differ, then the rest must match.
    std::size_t at = 0;
    while (at < newIds.size() && oldIds[at] == newIds[at]) {
        ++at;
    }
    for (std::size_t i = at; i < newIds.size(); ++i) {
        if (oldIds[i + 1] != newIds[i]) {
            return kChangeReset;
        }
    }
    if (row) {
        *row = static_cast<int>(at);
    }
    return kChangeRemoved;
}

const char *libraryFilterName(LibraryFilter filter)
{
    switch (filter) {
    case kFilterReady: return "ready";
    case kFilterProcessing: return "processing";
    case kFilterUnavailable: return "unavailable";
    case kFilterAll: break;
    }
    return "all";
}

LibraryFilter parseLibraryFilter(const std::string &name)
{
    if (name == "ready") {
        return kFilterReady;
    }
    if (name == "processing") {
        return kFilterProcessing;
    }
    if (name == "unavailable") {
        return kFilterUnavailable;
    }
    return kFilterAll;
}

bool libraryFilterMatches(LibraryFilter filter, DisplayState display)
{
    switch (filter) {
    case kFilterReady: return display == kDisplayReady;
    case kFilterProcessing:
        // One group for every state in which the book is not finished: the cover badge still
        // tells the four apart.
        return display == kDisplayQueued || display == kDisplayProcessing
            || display == kDisplayPaused || display == kDisplayFailed;
    case kFilterUnavailable: return display == kDisplayNotAvailable;
    case kFilterAll: break;
    }
    return true;
}

DisplayState libraryDisplayState(const std::string &stateName, bool available)
{
    bool known = false;
    const BookState state = parseBookState(stateName, &known);
    return displayStateFor(state, available ? kAvailable : kUnavailableMissing);
}

const char *libraryDisplayName(DisplayState display)
{
    switch (display) {
    case kDisplayReady: return "ready";
    case kDisplayQueued: return "queued";
    case kDisplayProcessing: return "processing";
    case kDisplayPaused: return "paused";
    case kDisplayFailed: return "failed";
    case kDisplayNotAvailable: break;
    }
    return "unavailable";
}

bool libraryDisplayIsGrey(DisplayState display)
{
    return display != kDisplayReady;
}

bool libraryDisplayHasSpinner(DisplayState display)
{
    return display == kDisplayProcessing;
}

LibraryCornerTag libraryCornerTag(DisplayState display, int progress)
{
    if (display != kDisplayReady) {
        return kCornerNone;
    }
    if (progress < 1) {
        return kCornerNew;
    }
    return progress >= 100 ? kCornerFinished : kCornerPercent;
}

void addLibraryCount(LibraryCounts *counts, const std::string &stateName, int count)
{
    if (!counts || count <= 0) {
        return;
    }
    bool known = false;
    switch (parseBookState(stateName, &known)) {
    case kBookReady: counts->ready += count; break;
    case kBookQueued: counts->queued += count; break;
    case kBookProcessing: counts->processing += count; break;
    case kBookPaused: counts->paused += count; break;
    case kBookFailed: counts->failed += count; break;
    }
}

bool shouldPublishProgress(int lastPublished, int percent, long long msSinceLast, int minIntervalMs)
{
    const int clamped = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
    if (clamped == lastPublished) {
        return false;
    }
    if (clamped == 0 || clamped == 100 || lastPublished < 0 || msSinceLast < 0) {
        return true;
    }
    return msSinceLast >= minIntervalMs;
}

} // namespace core
} // namespace berryreader

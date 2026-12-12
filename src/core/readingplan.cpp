#include "readingplan.h"

#include "chapterskip.h"

namespace berryreader {
namespace core {

ReadingError readingErrorForOpenFail(const std::string &reason)
{
    switch (openFailKindFromReason(reason)) {
    case kOpenFailNoReadableChapter:
        return kReadingNoReadableText;
    case kOpenFailLayout:
        return kReadingLayoutFailed;
    case kOpenFailDamaged:
    case kOpenFailNone:
        break;
    }
    return kReadingChapterUnreadable;
}

ReadingError readingErrorForPrepFail(ImportError importError, ParseError parseError)
{
    if (importError == kImportErrorNoOriginal) {
        return kReadingFilesMissing;
    }
    if (parseError == kParseErrorNoContent) {
        return kReadingNoReadableText;
    }
    return kReadingChapterUnreadable;
}

ReadingError readingErrorForRefusal(BookState state, bool available, bool hasGeneration)
{
    if (!available) {
        return kReadingUnavailable;
    }
    switch (state) {
    case kBookQueued:
    case kBookProcessing:
    case kBookPaused:
        return kReadingBuilding;
    case kBookFailed:
        return kReadingBuildFailed;
    case kBookReady:
        break;
    }
    return hasGeneration ? kReadingOk : kReadingNotReady;
}

bool readingErrorOffersRebuild(ReadingError error)
{
    // The queue owns every build now: a refusal never offers "Rebuild content" (the library does).
    return error != kReadingNoReadableText && error != kReadingLayoutFailed &&
           error != kReadingFilesMissing && error != kReadingBuilding &&
           error != kReadingBuildFailed && error != kReadingUnavailable;
}

int resolveChapterIndex(const std::vector<std::string> &hrefs, const std::string &href,
                        int spineIndex)
{
    if (hrefs.empty()) {
        return -1;
    }
    if (!href.empty()) {
        for (std::vector<std::string>::size_type i = 0; i < hrefs.size(); ++i) {
            if (hrefs[i] == href) {
                return static_cast<int>(i);
            }
        }
    }
    if (spineIndex >= 0 && static_cast<std::vector<std::string>::size_type>(spineIndex) < hrefs.size()) {
        return spineIndex;
    }
    return 0;
}

int adjacentChapter(int current, int count, int direction)
{
    if (current < 0 || current >= count) {
        return -1;
    }
    const int next = direction < 0 ? current - 1 : current + 1;
    return (next < 0 || next >= count) ? -1 : next;
}

} // namespace core
} // namespace berryreader

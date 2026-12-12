#include "chapterskip.h"

#include <cstddef>

namespace berryreader {
namespace core {

int findReadableChapter(const ChapterBlockCounts &counts, int start, int direction,
                        int chapterCount)
{
    if (chapterCount <= 0 || start < 0 || start >= chapterCount) {
        return -1;
    }
    const int step = direction < 0 ? -1 : 1;
    for (int chapter = start; chapter >= 0 && chapter < chapterCount; chapter += step) {
        if (counts.blockCount(chapter) > 0) {
            return chapter;
        }
    }
    return -1;
}

const char *openFailReason(OpenFailKind kind)
{
    switch (kind) {
    case kOpenFailNoReadableChapter:
        return "no readable chapter";
    case kOpenFailLayout:
        return "layout failed";
    case kOpenFailDamaged:
        return "file damaged";
    case kOpenFailNone:
        break;
    }
    return "";
}

OpenFailKind openFailKindFromReason(const std::string &reason)
{
    const OpenFailKind kinds[] = {kOpenFailNoReadableChapter, kOpenFailLayout, kOpenFailDamaged};
    for (std::size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); ++i) {
        if (reason == openFailReason(kinds[i])) {
            return kinds[i];
        }
    }
    return kOpenFailNone;
}

} // namespace core
} // namespace berryreader

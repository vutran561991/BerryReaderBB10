#include "bbifrows.h"

#include "tocview.h"

namespace berryreader {
namespace core {

std::vector<ChapterRowData> chapterRowsFromManifest(const BbifManifest &manifest)
{
    std::vector<ChapterRowData> rows;
    rows.reserve(manifest.chapters.size());
    for (std::size_t i = 0; i < manifest.chapters.size(); ++i) {
        ChapterRowData row;
        row.spineIndex = static_cast<int>(i);
        row.href = manifest.chapters[i].href;
        row.title = manifest.chapters[i].title;
        const unsigned long codepoints = manifest.chapters[i].codepoints;
        row.charCount = codepoints > 0x7ffffffful ? 0x7fffffff : static_cast<int>(codepoints);
        rows.push_back(row);
    }
    return rows;
}

std::vector<TocRowData> tocRowsFromBbif(const std::vector<BbifTocEntry> &toc)
{
    std::vector<TocRowData> rows;
    for (std::size_t i = 0; i < toc.size() && rows.size() < kMaxStoredTocRows; ++i) {
        if (toc[i].href.empty()) {
            continue;
        }
        TocRowData row;
        row.position = static_cast<int>(rows.size());
        row.level = toc[i].level < 0 ? 0 : (toc[i].level > kMaxTocLevel ? kMaxTocLevel : toc[i].level);
        row.title = toc[i].title;
        row.href = toc[i].fragment.empty() ? toc[i].href : toc[i].href + "#" + toc[i].fragment;
        rows.push_back(row);
    }
    return rows;
}

} // namespace core
} // namespace berryreader

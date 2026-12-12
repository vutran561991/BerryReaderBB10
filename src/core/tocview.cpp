#include "tocview.h"

#include <map>

#include "sanitizepolicy.h"

namespace berryreader {
namespace core {

namespace {

std::string titleOf(const std::vector<std::string> &titles, std::size_t index)
{
    return index < titles.size() ? titles[index] : std::string();
}

int findChapter(const std::map<std::string, int> &index, const std::string &path)
{
    const std::map<std::string, int>::const_iterator it = index.find(path);
    return it == index.end() ? -1 : it->second;
}

} // namespace

std::vector<TocItem> buildTocItems(const std::vector<TocRow> &rows,
                                   const std::vector<std::string> &chapterHrefs,
                                   const std::vector<std::string> &chapterTitles)
{
    // The first chapter wins when an href appears twice (the parser keeps the spine unique).
    std::map<std::string, int> index;
    for (std::size_t i = chapterHrefs.size(); i > 0; --i) {
        index[chapterHrefs[i - 1]] = static_cast<int>(i - 1);
    }
    std::vector<TocItem> items;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const std::string &href = rows[i].href;
        const std::string::size_type hash = href.find('#');
        const int spine = findChapter(index, href.substr(0, hash));
        if (spine < 0) {
            continue;
        }
        TocItem item;
        item.spineIndex = spine;
        item.level = rows[i].level < 0 ? 0 : (rows[i].level > kMaxTocLevel ? kMaxTocLevel
                                                                            : rows[i].level);
        item.title = rows[i].title.empty() ? titleOf(chapterTitles, static_cast<std::size_t>(spine))
                                           : rows[i].title;
        if (hash != std::string::npos && isSafeIdentifier(href.substr(hash + 1))) {
            item.fragment = href.substr(hash + 1);
        }
        items.push_back(item);
    }
    if (!items.empty()) {
        return items;
    }
    for (std::size_t i = 0; i < chapterHrefs.size(); ++i) {
        TocItem item;
        item.spineIndex = static_cast<int>(i);
        item.title = titleOf(chapterTitles, i);
        items.push_back(item);
    }
    return items;
}

} // namespace core
} // namespace berryreader

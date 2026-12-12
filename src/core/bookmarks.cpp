#include "bookmarks.h"

namespace berryreader {
namespace core {

namespace {

bool isContinuation(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

} // namespace

BookmarkAddResult decideBookmarkAdd(const std::vector<Anchor> &existing, const Anchor &candidate)
{
    if (candidate.chapterHref.empty() || candidate.contentVersion.empty()) {
        return kBookmarkNoPosition;
    }
    for (std::size_t i = 0; i < existing.size(); ++i) {
        if (existing[i].charOffset == candidate.charOffset &&
            existing[i].chapterHref == candidate.chapterHref &&
            existing[i].contentVersion == candidate.contentVersion) {
            return kBookmarkDuplicate;
        }
    }
    return existing.size() >= kMaxBookmarksPerBook ? kBookmarkLimit : kBookmarkAdded;
}

std::string bookmarkPreview(const std::string &snippet)
{
    std::string out;
    bool pendingSpace = false;
    std::string::size_type i = 0;
    // A damaged snippet may start inside a character: skip its continuation bytes.
    while (i < snippet.size() && isContinuation(static_cast<unsigned char>(snippet[i]))) {
        ++i;
    }
    for (; i < snippet.size() && out.size() <= kBookmarkPreviewMax; ++i) {
        const unsigned char c = static_cast<unsigned char>(snippet[i]);
        if (c <= 0x20 || c == 0x7F) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out += ' ';
            pendingSpace = false;
        }
        out += snippet[i];
    }
    if (out.size() <= kBookmarkPreviewMax) {
        return out;
    }
    // Cut without leaving half of a UTF-8 character at the end.
    std::string::size_type cut = kBookmarkPreviewMax;
    while (cut > 0 && isContinuation(static_cast<unsigned char>(out[cut]))) {
        --cut;
    }
    out.erase(cut);
    while (!out.empty() && out[out.size() - 1] == ' ') {
        out.erase(out.size() - 1);
    }
    return out;
}

const char *bookmarkAddResultName(BookmarkAddResult result)
{
    switch (result) {
    case kBookmarkAdded: return "added";
    case kBookmarkDuplicate: return "duplicate";
    case kBookmarkLimit: return "limit";
    case kBookmarkNoPosition: return "no_position";
    case kBookmarkFailed: return "failed";
    }
    return "unknown";
}

} // namespace core
} // namespace berryreader

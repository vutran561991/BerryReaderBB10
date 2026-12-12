#include "anchor.h"

namespace berryreader {
namespace core {

Anchor::Anchor() : spineIndex(0), charOffset(0)
{
}

namespace {

/** Replaces control characters with spaces and cuts to `maxBytes`. */
std::string cleanBounded(const std::string &s, std::string::size_type maxBytes)
{
    std::string out;
    for (std::string::size_type i = 0; i < s.size() && out.size() < maxBytes; ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        out += (c < 0x20 || c == 0x7f) ? ' ' : s[i];
    }
    return out;
}

/** Cuts to `maxBytes` without leaving half of a UTF-8 character at the end. */
std::string cutOnCharacter(const std::string &s, std::string::size_type maxBytes)
{
    if (s.size() <= maxBytes) {
        return s;
    }
    std::string::size_type cut = maxBytes;
    // A continuation byte (10xxxxxx) at the cut means the character started earlier.
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    return s.substr(0, cut);
}

} // namespace

std::string contentVersionOf(const std::string &content)
{
    unsigned long hash = 2166136261UL; // FNV offset basis
    for (std::string::size_type i = 0; i < content.size(); ++i) {
        hash ^= static_cast<unsigned char>(content[i]);
        hash = (hash * 16777619UL) & 0xFFFFFFFFUL; // FNV prime, kept to 32 bits
    }
    static const char digits[] = "0123456789abcdef";
    std::string out(8, '0');
    for (int i = 7; i >= 0; --i) {
        out[i] = digits[hash & 0xF];
        hash >>= 4;
    }
    return out;
}

Anchor makeAnchor(const std::string &chapterHref, int spineIndex, int charOffset,
                  const std::string &snippet, const std::string &contentVersion)
{
    Anchor a;
    a.chapterHref = cutOnCharacter(cleanBounded(chapterHref, kAnchorHrefMax + 4), kAnchorHrefMax);
    a.spineIndex = spineIndex < 0 ? 0 : spineIndex;
    a.charOffset = charOffset < 0 ? 0 : (charOffset > kAnchorMaxOffset ? kAnchorMaxOffset : charOffset);
    a.snippet = cutOnCharacter(cleanBounded(snippet, kAnchorSnippetMax + 4), kAnchorSnippetMax);
    a.contentVersion = cleanBounded(contentVersion, kAnchorVersionMax);
    return a;
}

bool anchorMatchesChapter(const Anchor &anchor, const std::string &chapterHref,
                          const std::string &contentVersion)
{
    return !contentVersion.empty() && anchor.chapterHref == chapterHref
        && anchor.contentVersion == contentVersion;
}

int clampAnchorOffset(int offset, int total)
{
    if (total <= 0 || offset < 0) {
        return 0;
    }
    return offset > total ? total : offset;
}

int anchorProgressPermille(int offset, int total)
{
    if (total <= 0) {
        return 0;
    }
    const int o = clampAnchorOffset(offset, total);
    return static_cast<int>(o * 1000.0 / total);
}

int progressPercent(int offset, int total, bool atEnd)
{
    return atEnd ? 100 : anchorProgressPermille(offset, total) / 10;
}

} // namespace core
} // namespace berryreader

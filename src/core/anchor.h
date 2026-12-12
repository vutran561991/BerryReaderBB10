#ifndef BERRYREADER_CORE_ANCHOR_H
#define BERRYREADER_CORE_ANCHOR_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

namespace berryreader {
namespace core {

/** Longest snippet kept in an anchor (bytes of UTF-8). */
const std::string::size_type kAnchorSnippetMax = 40;
/** Longest chapter href or content version kept in an anchor (bytes). */
const std::string::size_type kAnchorHrefMax = 512;
const std::string::size_type kAnchorVersionMax = 64;
/** Largest character offset accepted anywhere (matches the page message limit). */
const int kAnchorMaxOffset = 100000000;

/**
 * A reading position. It is never a page number or a pixel value:
 * `charOffset` counts UTF-16 code units over the text nodes of the chapter body, in
 * document order (raw node lengths, as the removed WebView script counted them; kept so that
 * stored positions can still be remapped). `chapterHref` and
 * `snippet` let a future chunked format remap an old anchor; `contentVersion` says
 * which text the offset was measured on.
 */
struct Anchor {
    Anchor();

    std::string chapterHref;    ///< Chapter id inside the book (EPUB spine href).
    int spineIndex;             ///< Position of the chapter in the spine, 0-based.
    int charOffset;             ///< First visible character, 0..kAnchorMaxOffset.
    std::string snippet;        ///< Up to kAnchorSnippetMax bytes of text at the offset.
    std::string contentVersion; ///< contentVersionOf() of the chapter body.
};

/**
 * Version tag of a chapter body: 32-bit FNV-1a over the bytes, as 8 lowercase hex
 * digits. An offset is only trusted for content with the same tag.
 */
std::string contentVersionOf(const std::string &content);

/**
 * Builds an anchor from untrusted parts: control characters become spaces, texts are
 * cut to their limits (the snippet on a UTF-8 character boundary), a negative spine
 * index becomes 0 and the offset is forced into 0..kAnchorMaxOffset.
 */
Anchor makeAnchor(const std::string &chapterHref, int spineIndex, int charOffset,
                  const std::string &snippet, const std::string &contentVersion);

/**
 * True when `anchor` was measured on this very chapter text: same href and same
 * non-empty content version. Only then may its offset be used without remapping.
 */
bool anchorMatchesChapter(const Anchor &anchor, const std::string &chapterHref,
                          const std::string &contentVersion);

/** Forces an offset into 0..total (total <= 0 gives 0). */
int clampAnchorOffset(int offset, int total);

/**
 * Reading progress inside the chapter, 0..1000, from the first visible character.
 * `total` is the character count of the chapter; total <= 0 gives 0.
 */
int anchorProgressPermille(int offset, int total);

/**
 * Whole percent (0..100) to show. The first visible character never reaches the end of
 * the text, so `atEnd` (the last page is on screen) forces 100.
 */
int progressPercent(int offset, int total, bool atEnd);

} // namespace core
} // namespace berryreader

#endif

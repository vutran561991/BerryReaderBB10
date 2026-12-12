#include "bbifanchor.h"

#include "bbifformat.h"
#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

std::string cleanField(const std::string &raw, std::size_t maxBytes)
{
    std::string out;
    out.reserve(raw.size() < maxBytes ? raw.size() : maxBytes);
    for (std::size_t i = 0; i < raw.size() && out.size() < maxBytes; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        out += (c < 0x20U || c == 0x7FU) ? ' ' : raw[i];
    }
    // Never leave a trailing truncated UTF-8 continuation sequence.
    std::size_t end = out.size();
    while (end > 0 && (static_cast<unsigned char>(out[end - 1]) & 0xC0U) == 0x80U) {
        --end;
    }
    if (end > 0 && static_cast<unsigned char>(out[end - 1]) >= 0xC0U) {
        // Check if the lead byte's full sequence fits inside out.size().
        std::size_t pos = end - 1;
        unsigned long cp = 0;
        decodeUtf8(out, &pos, &cp);
        if (cp == kReplacementCharacter && static_cast<unsigned char>(out[end - 1]) >= 0xC0U) {
            out.resize(end - 1);
        }
    }
    return out;
}

bool isWhitespaceOrControl(unsigned char c)
{
    return c <= 0x20U || c == 0x7FU;
}

void normalizeWithMap(const std::string &raw, std::string *norm, std::vector<std::size_t> *origMap)
{
    norm->clear();
    if (origMap != 0) {
        origMap->clear();
    }
    bool pendingSpace = false;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (isWhitespaceOrControl(c)) {
            if (!norm->empty()) {
                pendingSpace = true;
            }
        } else {
            if (pendingSpace) {
                norm->push_back(' ');
                if (origMap != 0) {
                    origMap->push_back(i);
                }
                pendingSpace = false;
            }
            norm->push_back(raw[i]);
            if (origMap != 0) {
                origMap->push_back(i);
            }
        }
    }
}

std::string snippetAtByte(const std::string &text, std::size_t byteOffset)
{
    if (byteOffset >= text.size()) {
        return std::string();
    }
    return cleanField(text.substr(byteOffset, kAnchorSnippetMax), kAnchorSnippetMax);
}

std::size_t pickChapter(const Anchor &legacy, const IBbifChapterSource &source)
{
    const std::size_t count = source.chapterCount();
    if (!legacy.chapterHref.empty()) {
        for (std::size_t i = 0; i < count; ++i) {
            if (source.chapterHref(i) == legacy.chapterHref) {
                return i;
            }
        }
    }
    if (legacy.spineIndex <= 0) {
        return 0;
    }
    const std::size_t idx = static_cast<std::size_t>(legacy.spineIndex);
    return idx < count ? idx : count - 1;
}

unsigned long computeTargetCodepoint(long long legacyOffset, unsigned long legacyChapterChars,
                                     unsigned long bbifTotalCodepoints)
{
    if (legacyOffset <= 0 || bbifTotalCodepoints == 0) {
        return 0;
    }
    const unsigned long denom = legacyChapterChars > 0 ? legacyChapterChars : bbifTotalCodepoints;
    if (static_cast<unsigned long long>(legacyOffset) >= static_cast<unsigned long long>(denom)) {
        return bbifTotalCodepoints;
    }
    return static_cast<unsigned long>(
        (static_cast<unsigned long long>(legacyOffset) *
         static_cast<unsigned long long>(bbifTotalCodepoints)) /
        static_cast<unsigned long long>(denom));
}

class RemapVisitor : public IBbifSliceVisitor
{
public:
    RemapVisitor(const std::string &normSnippet, unsigned long targetCp)
        : m_snippet(normSnippet)
        , m_targetCp(targetCp)
        , m_hasSnippetMatch(false)
        , m_bestDistance(0)
        , m_snippetBlockId(0)
        , m_snippetCpOffset(0)
        , m_hasFallback(false)
        , m_fallbackBlockId(0)
        , m_fallbackCpOffset(0)
    {
    }

    bool onBlock(const BbifBlockSlice &slice)
    {
        // Track proportional fallback block as we stream blocks in order.
        if (!m_hasFallback || slice.cumCodepoints <= m_targetCp) {
            m_hasFallback = true;
            m_fallbackBlockId = slice.blockId;
            unsigned long rel = m_targetCp >= slice.cumCodepoints
                ? (m_targetCp - slice.cumCodepoints)
                : 0UL;
            if (rel > slice.codepointCount) {
                rel = slice.codepointCount;
            }
            m_fallbackCpOffset = rel;
            m_fallbackSnippet = snippetAtByte(
                slice.text, byteOffsetForCodepoint(slice.text, static_cast<std::size_t>(rel)));
        }

        if (!m_snippet.empty() && !slice.text.empty()) {
            std::string normBlock;
            std::vector<std::size_t> origMap;
            normalizeWithMap(slice.text, &normBlock, &origMap);
            std::string::size_type pos = normBlock.find(m_snippet);
            while (pos != std::string::npos) {
                const std::size_t origByte = origMap[pos];
                const unsigned long cpInBlock =
                    static_cast<unsigned long>(codepointIndexForByte(slice.text, origByte));
                const unsigned long globalCp = slice.cumCodepoints + cpInBlock;
                const unsigned long dist = globalCp >= m_targetCp
                    ? (globalCp - m_targetCp)
                    : (m_targetCp - globalCp);
                if (!m_hasSnippetMatch || dist < m_bestDistance) {
                    m_hasSnippetMatch = true;
                    m_bestDistance = dist;
                    m_snippetBlockId = slice.blockId;
                    m_snippetCpOffset = cpInBlock;
                    m_matchedSnippet = snippetAtByte(slice.text, origByte);
                }
                pos = normBlock.find(m_snippet, pos + 1);
            }
        }
        return true;
    }

    bool hasSnippetMatch() const { return m_hasSnippetMatch; }
    unsigned long snippetBlockId() const { return m_snippetBlockId; }
    unsigned long snippetCpOffset() const { return m_snippetCpOffset; }
    const std::string &matchedSnippet() const { return m_matchedSnippet; }

    bool hasFallback() const { return m_hasFallback; }
    unsigned long fallbackBlockId() const { return m_fallbackBlockId; }
    unsigned long fallbackCpOffset() const { return m_fallbackCpOffset; }
    const std::string &fallbackSnippet() const { return m_fallbackSnippet; }

private:
    std::string m_snippet;
    unsigned long m_targetCp;
    bool m_hasSnippetMatch;
    unsigned long m_bestDistance;
    unsigned long m_snippetBlockId;
    unsigned long m_snippetCpOffset;
    std::string m_matchedSnippet;
    bool m_hasFallback;
    unsigned long m_fallbackBlockId;
    unsigned long m_fallbackCpOffset;
    std::string m_fallbackSnippet;
};

class SliceVectorSource : public IBbifChapterSource
{
public:
    SliceVectorSource(const std::vector<std::string> &hrefs,
                      const std::vector<BbifBlockSlice> &slices,
                      const std::string &hash)
        : m_hrefs(hrefs), m_slices(slices), m_hash(hash)
    {
    }

    std::size_t chapterCount() const { return m_hrefs.size(); }
    std::string chapterHref(std::size_t idx) const { return idx < m_hrefs.size() ? m_hrefs[idx] : std::string(); }
    std::string chapterContentHash(std::size_t) const { return m_hash; }

    unsigned long chapterTotalCodepoints(std::size_t) const
    {
        if (m_slices.empty()) {
            return 0UL;
        }
        const BbifBlockSlice &last = m_slices.back();
        return last.cumCodepoints + last.codepointCount;
    }

    bool visitChapterBlocks(std::size_t, IBbifSliceVisitor *visitor) const
    {
        for (std::size_t i = 0; i < m_slices.size(); ++i) {
            if (!visitor->onBlock(m_slices[i])) {
                return false;
            }
        }
        return true;
    }

private:
    const std::vector<std::string> &m_hrefs;
    const std::vector<BbifBlockSlice> &m_slices;
    std::string m_hash;
};

} // namespace

BbifAnchor::BbifAnchor()
    : spineIndex(0)
    , blockId(0)
    , codepointOffset(0)
    , offsetUnit(kOffsetUnitCodepoint)
{
}

BbifAnchor makeBbifAnchor(const std::string &generation, const std::string &chapterHref,
                          int spineIndex, unsigned long blockId, unsigned long codepointOffset,
                          const std::string &snippet, const std::string &contentHash)
{
    BbifAnchor a;
    a.generation = cleanField(generation, kBbifMetaIdMax);
    a.chapterHref = cleanField(chapterHref, kAnchorHrefMax);
    a.spineIndex = spineIndex < 0 ? 0 : spineIndex;
    a.blockId = blockId;
    a.codepointOffset = codepointOffset;
    a.offsetUnit = kOffsetUnitCodepoint;
    a.snippet = cleanField(snippet, kAnchorSnippetMax);
    a.contentHash = cleanField(contentHash, kBbifMetaIdMax);
    return a;
}

bool resolveTocFragment(const std::vector<BbifFragmentTarget> &targets,
                        const std::string &chapterHref, const std::string &fragment,
                        unsigned long *outBlockId, unsigned long *outCodepointOffset)
{
    if (fragment.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (targets[i].chapterHref == chapterHref && targets[i].fragment == fragment) {
            if (outBlockId != 0) {
                *outBlockId = targets[i].blockId;
            }
            if (outCodepointOffset != 0) {
                *outCodepointOffset = targets[i].codepointOffset;
            }
            return true;
        }
    }
    return false;
}

bool resolveTocFragment(const std::vector<BbifTocEntry> &toc,
                        const std::string &chapterHref, const std::string &fragment,
                        unsigned long *outBlockId, unsigned long *outCodepointOffset)
{
    if (fragment.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < toc.size(); ++i) {
        if (toc[i].href == chapterHref && toc[i].fragment == fragment) {
            if (outBlockId != 0) {
                *outBlockId = toc[i].blockId;
            }
            if (outCodepointOffset != 0) {
                *outCodepointOffset = toc[i].codepointOffset;
            }
            return true;
        }
    }
    return false;
}

BbifRemapResult remapLegacyAnchor(const Anchor &legacy, const std::string &generation,
                                  const IBbifChapterSource &source,
                                  unsigned long legacyChapterChars)
{
    BbifRemapResult res;
    if (source.chapterCount() == 0) {
        return res;
    }
    const std::size_t chapterIdx = pickChapter(legacy, source);
    const std::string href = source.chapterHref(chapterIdx);
    const std::string hash = source.chapterContentHash(chapterIdx);
    const unsigned long totalCp = source.chapterTotalCodepoints(chapterIdx);
    const unsigned long targetCp = computeTargetCodepoint(
        static_cast<long long>(legacy.charOffset), legacyChapterChars, totalCp);

    std::string normSnippet;
    normalizeWithMap(legacy.snippet, &normSnippet, 0);

    RemapVisitor visitor(normSnippet, targetCp);
    if (!source.visitChapterBlocks(chapterIdx, &visitor)) {
        return res;
    }

    res.ok = true;
    res.matchedChapterIndex = chapterIdx;
    if (visitor.hasSnippetMatch()) {
        res.matchedBySnippet = true;
        res.anchor = makeBbifAnchor(generation, href, static_cast<int>(chapterIdx),
                                    visitor.snippetBlockId(), visitor.snippetCpOffset(),
                                    visitor.matchedSnippet(), hash);
    } else if (visitor.hasFallback()) {
        res.anchor = makeBbifAnchor(generation, href, static_cast<int>(chapterIdx),
                                    visitor.fallbackBlockId(), visitor.fallbackCpOffset(),
                                    visitor.fallbackSnippet(), hash);
    } else {
        res.anchor = makeBbifAnchor(generation, href, static_cast<int>(chapterIdx),
                                    0UL, 0UL, legacy.snippet, hash);
    }
    return res;
}

BbifRemapResult remapLegacyAnchorFromSlices(const Anchor &legacy, const std::string &generation,
                                            const std::vector<std::string> &chapterHrefs,
                                            const std::vector<BbifBlockSlice> &chapterBlocks,
                                            const std::string &contentHash,
                                            unsigned long legacyChapterChars)
{
    SliceVectorSource source(chapterHrefs, chapterBlocks, contentHash);
    return remapLegacyAnchor(legacy, generation, source, legacyChapterChars);
}

} // namespace core
} // namespace berryreader

#ifndef BERRYREADER_CORE_LINKTARGETS_H
#define BERRYREADER_CORE_LINKTARGETS_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Targets of the links inside a book. A block is written while its chapter is walked, so the
// target of a forward link is not known yet when the link is met. Preparation therefore walks the
// book twice: a first pass into BbifNullSink collects every (chapter, id) -> position, the second
// pass writes the book and fills the link runs from that table.

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "bbifwriter.h"

namespace berryreader {
namespace core {

/** Largest number of anchors one book contributes; later ones are not link targets. */
const std::size_t kMaxLinkTargets = 65536;

/** A writer sink that keeps nothing: the first pass only needs block ids and anchors. */
class BbifNullSink : public BbifWriteSink
{
public:
    bool writeContent(const unsigned char *, std::size_t) { return true; }
    bool writeContentHeaderAtStart(const unsigned char[kBbifHeaderBytes]) { return true; }
    bool writeIndex(const unsigned char *, std::size_t) { return true; }
    bool writeIndexHeaderAtStart(const unsigned char[kBbifIndexHeaderBytes]) { return true; }
    bool writeStyles(const unsigned char *, std::size_t) { return true; }
};

/** Bounded table of the anchors of a book. */
class LinkTargets
{
public:
    /** Records the anchors; the first position of a repeated id in a chapter wins. */
    void add(const std::vector<BbifWrittenAnchor> &anchors);

    /** @return false when the chapter has no anchor `id` */
    bool find(unsigned long chapterIndex, const std::string &id, unsigned long *blockId,
              unsigned long *codepointOffset) const;

    std::size_t size() const { return m_targets.size(); }

private:
    typedef std::pair<unsigned long, std::string> Key;
    typedef std::pair<unsigned long, unsigned long> Position;

    std::map<Key, Position> m_targets;
};

/**
 * Splits a link of the chapter file `baseFile` into the archive path it opens and its decoded
 * fragment ("#id" opens `baseFile` itself).
 * @return false for anything that is not a place inside the book: an empty link, a URL scheme, an
 *         absolute or network path, a path that climbs out of the book (core::resolveHref)
 */
bool splitBookLink(const std::string &baseFile, const std::string &href, std::string *path,
                   std::string *fragment);

/**
 * Points a link run at chapter `chapterIndex`: at the anchor `fragment` when `targets` knows it,
 * otherwise (no fragment, unknown id, no table) at the top of the chapter.
 */
void setLinkTarget(unsigned long chapterIndex, const std::string &fragment,
                   const LinkTargets *targets, BbifInlineRun *run);

} // namespace core
} // namespace berryreader

#endif

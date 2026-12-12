#include "linktargets.h"

#include "epubpackage.h"
#include "sanitizepolicy.h"

namespace berryreader {
namespace core {

void LinkTargets::add(const std::vector<BbifWrittenAnchor> &anchors)
{
    for (std::size_t i = 0; i < anchors.size() && m_targets.size() < kMaxLinkTargets; ++i) {
        // insert() keeps an existing entry: the first element with an id is the one a link means.
        m_targets.insert(std::make_pair(Key(anchors[i].chapterIndex, anchors[i].id),
                                        Position(anchors[i].blockId, anchors[i].codepointOffset)));
    }
}

bool LinkTargets::find(unsigned long chapterIndex, const std::string &id, unsigned long *blockId,
                       unsigned long *codepointOffset) const
{
    const std::map<Key, Position>::const_iterator it = m_targets.find(Key(chapterIndex, id));
    if (it == m_targets.end()) {
        return false;
    }
    if (blockId != 0) {
        *blockId = it->second.first;
    }
    if (codepointOffset != 0) {
        *codepointOffset = it->second.second;
    }
    return true;
}

bool splitBookLink(const std::string &baseFile, const std::string &href, std::string *path,
                   std::string *fragment)
{
    if (path == 0 || fragment == 0 || href.empty()) {
        return false;
    }
    if (href[0] == '#') {
        // Same file. resolveHref() needs a path, so a fixed one carries the fragment through the
        // same decoding and checks as any other link.
        std::string unused;
        if (!resolveHref(baseFile, "x" + href, &unused, fragment)) {
            return false;
        }
        *path = baseFile;
        return true;
    }
    return resolveHref(baseFile, href, path, fragment);
}

void setLinkTarget(unsigned long chapterIndex, const std::string &fragment,
                   const LinkTargets *targets, BbifInlineRun *run)
{
    if (run == 0) {
        return;
    }
    run->targetChapterIndex = static_cast<unsigned int>(chapterIndex);
    run->targetBlockId = kBbifNoBlock;
    run->targetCodepointOffset = 0;
    unsigned long block = 0;
    unsigned long offset = 0;
    if (targets != 0 && isSafeIdentifier(fragment) &&
        targets->find(chapterIndex, fragment, &block, &offset)) {
        run->targetBlockId = block;
        run->targetCodepointOffset = offset;
    }
}

} // namespace core
} // namespace berryreader

#include "windowtarget.h"

namespace berryreader {
namespace core {

WindowTarget WindowTarget::chapterStart()
{
    return WindowTarget();
}

WindowTarget WindowTarget::block(unsigned long blockId, unsigned long offsetInBlock)
{
    WindowTarget t;
    t.kind = kTargetBlock;
    t.blockId = blockId;
    t.offset = offsetInBlock;
    return t;
}

WindowTarget WindowTarget::chapterOffset(unsigned long offsetFromChapterStart)
{
    WindowTarget t;
    t.kind = kTargetChapterOffset;
    t.offset = offsetFromChapterStart;
    return t;
}

WindowTarget WindowTarget::chapterEnd()
{
    WindowTarget t;
    t.kind = kTargetChapterEnd;
    return t;
}

WindowTarget WindowTarget::beforeBlock(unsigned long blockId)
{
    WindowTarget t;
    t.kind = kTargetBeforeBlock;
    t.blockId = blockId;
    return t;
}

ResolvedTarget ResolvedTarget::at(unsigned long blockId, unsigned long offsetInBlock)
{
    ResolvedTarget r;
    r.kind = kTargetBlock;
    r.blockId = blockId;
    r.offset = offsetInBlock;
    return r;
}

bool resolveWindowTarget(const BbifReader &reader, unsigned long chapterIndex,
                         unsigned long firstBlock, unsigned long blockCount,
                         const WindowTarget &target, ResolvedTarget *out)
{
    if (out == 0 || blockCount == 0) {
        return false;
    }
    const unsigned long lastBlock = firstBlock + blockCount - 1;
    *out = ResolvedTarget();
    switch (target.kind) {
    case kTargetChapterEnd:
        if (!reader.readIndexRecord(lastBlock, &out->center)) {
            return false;
        }
        out->kind = kTargetChapterEnd;
        out->blockId = lastBlock;
        out->offset = out->center.codepointCount;
        return true;
    case kTargetBeforeBlock:
        if (target.blockId <= firstBlock || target.blockId > lastBlock) {
            return false;
        }
        // The window is centred on the block that precedes it, so both stay inside it.
        if (!reader.readIndexRecord(target.blockId - 1, &out->center)) {
            return false;
        }
        out->kind = kTargetBeforeBlock;
        out->blockId = target.blockId;
        out->offset = 0;
        return true;
    case kTargetChapterOffset: {
        unsigned long inBlock = 0;
        if (!reader.locateChapterOffset(chapterIndex, target.offset, &out->center, &inBlock)) {
            return false;
        }
        out->kind = kTargetBlock;
        out->blockId = out->center.blockId;
        out->offset = inBlock;
        return true;
    }
    case kTargetBlock:
        if (target.blockId >= firstBlock && target.blockId <= lastBlock) {
            if (!reader.readIndexRecord(target.blockId, &out->center)) {
                return false;
            }
            out->kind = kTargetBlock;
            out->blockId = target.blockId;
            out->offset = target.offset;
            return true;
        }
        break;  // not in this chapter: open it at the start
    case kTargetChapterStart:
        break;
    }
    if (!reader.readIndexRecord(firstBlock, &out->center)) {
        return false;
    }
    out->kind = kTargetBlock;
    out->blockId = firstBlock;
    out->offset = 0;
    return true;
}

bool boundaryStepTarget(int dir, unsigned long windowFirstBlock, unsigned long windowLastBlock,
                        unsigned long chapterFirstBlock, unsigned long chapterBlockCount,
                        WindowTarget *out)
{
    if (out == 0) {
        return false;
    }
    if (dir > 0) {
        if (windowLastBlock + 1 >= chapterFirstBlock + chapterBlockCount) {
            return false;
        }
        *out = WindowTarget::block(windowLastBlock + 1, 0UL);
        return true;
    }
    if (windowFirstBlock <= chapterFirstBlock) {
        return false;
    }
    *out = WindowTarget::beforeBlock(windowFirstBlock);
    return true;
}

int scrollRemainder(int requested, int scrollBefore, int scrollAfter)
{
    return requested - (scrollAfter - scrollBefore);
}

bool buildPagesForTarget(const std::vector<LayoutBlock> &blocks, const LayoutConfig &config,
                         const ResolvedTarget &target, std::vector<PageSlice> *pages,
                         int *pageIndex)
{
    const Paginator paginator;
    if (pages == 0 || pageIndex == 0) {
        return false;
    }
    switch (target.kind) {
    case kTargetChapterEnd:
        if (!paginator.buildPagesFromEnd(blocks, config, pages)) {
            return false;
        }
        *pageIndex = pages->empty() ? 0 : static_cast<int>(pages->size()) - 1;
        return true;
    case kTargetBeforeBlock:
        return paginator.buildPagesEndingBefore(blocks, config, target.blockId, target.offset,
                                                pages, pageIndex);
    default:
        return paginator.buildPagesAround(blocks, config, target.blockId, target.offset, pages,
                                          pageIndex);
    }
}

} // namespace core
} // namespace berryreader

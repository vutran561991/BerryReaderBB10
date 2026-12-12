#include "textlayout.h"

#include <algorithm>

namespace berryreader {
namespace core {

namespace {

struct StyledSegment {
    std::size_t start;
    std::size_t length;
    unsigned long script;
    unsigned char bidiLevel;
    bool bold;
    bool italic;
    bool underline;
    bool strike;
    bool isLink;
};

bool isSpaceByte(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

void splitBySubRange(const std::string &text, std::size_t rangeStart, std::size_t rangeEnd,
                     const std::vector<ScriptRun> &scriptRuns,
                     const std::vector<BbifInlineRun> &inlineRuns,
                     const std::vector<BbifStyleEntry> &styles,
                     const BlockTypography &typo, std::vector<StyledSegment> *out)
{
    out->clear();
    if (rangeEnd <= rangeStart) {
        return;
    }
    std::vector<std::size_t> cuts;
    cuts.push_back(rangeStart);
    cuts.push_back(rangeEnd);
    for (std::size_t i = 0; i < scriptRuns.size(); ++i) {
        const std::size_t s = scriptRuns[i].start;
        const std::size_t e = s + scriptRuns[i].length;
        if (s > rangeStart && s < rangeEnd) cuts.push_back(s);
        if (e > rangeStart && e < rangeEnd) cuts.push_back(e);
    }
    for (std::size_t i = 0; i < inlineRuns.size(); ++i) {
        const std::size_t s = static_cast<std::size_t>(inlineRuns[i].byteOffset);
        const std::size_t e = s + static_cast<std::size_t>(inlineRuns[i].byteLength);
        if (s > rangeStart && s < rangeEnd) cuts.push_back(s);
        if (e > rangeStart && e < rangeEnd) cuts.push_back(e);
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
        const std::size_t segStart = cuts[i];
        const std::size_t segEnd = cuts[i + 1];
        if (segEnd <= segStart) {
            continue;
        }
        StyledSegment seg;
        seg.start = segStart;
        seg.length = segEnd - segStart;
        seg.script = 0;
        seg.bidiLevel = 0;
        seg.bold = typo.defaultBold;
        seg.italic = typo.defaultItalic;
        seg.underline = false;
        seg.strike = false;
        seg.isLink = false;
        for (std::size_t r = 0; r < scriptRuns.size(); ++r) {
            if (segStart >= scriptRuns[r].start &&
                segStart < scriptRuns[r].start + scriptRuns[r].length) {
                seg.script = scriptRuns[r].script;
                seg.bidiLevel = scriptRuns[r].bidiLevel;
                break;
            }
        }
        for (std::size_t r = 0; r < inlineRuns.size(); ++r) {
            const std::size_t rs = static_cast<std::size_t>(inlineRuns[r].byteOffset);
            const std::size_t re = rs + static_cast<std::size_t>(inlineRuns[r].byteLength);
            if (segStart >= rs && segStart < re) {
                if ((inlineRuns[r].flags & kInlineLink) != 0) {
                    seg.isLink = true;
                    seg.underline = true;
                }
                for (std::size_t s = 0; s < styles.size(); ++s) {
                    if (styles[s].styleId == inlineRuns[r].styleId) {
                        if (styles[s].fontWeight != 0) seg.bold = true;
                        if (styles[s].fontStyle != 0) seg.italic = true;
                        if (styles[s].textDecoration == 1) seg.underline = true;
                        if (styles[s].textDecoration == 2) seg.strike = true;
                        break;
                    }
                }
            }
        }
        (void)text;
        out->push_back(seg);
    }
}

void fallbackAnalyzeBidi(const std::string &text, std::vector<ScriptRun> *runs)
{
    runs->clear();
    if (!text.empty()) {
        runs->push_back(ScriptRun(0, text.size(), scriptTag("Latn"), 0));
    }
}

void fallbackLineBreaks(const std::string &text, std::vector<LineBreak> *breaks)
{
    breaks->clear();
    for (std::size_t i = 0; i < text.size();) {
        const char ch = text[i];
        std::size_t next = nextClusterBoundary(text, i);
        if (next <= i) next = i + 1;
        if (ch == '\n') {
            breaks->push_back(LineBreak(next, true));
        } else if (ch == ' ' || ch == '\t') {
            breaks->push_back(LineBreak(next, false));
        }
        i = next;
    }
    if (breaks->empty() || breaks->back().offset != text.size()) {
        breaks->push_back(LineBreak(text.size(), true));
    }
}

std::size_t trimTrailingWhitespaceEnd(const std::string &text, std::size_t start, std::size_t end)
{
    while (end > start && isSpaceByte(text[end - 1])) {
        --end;
    }
    return end;
}

bool shapeLineSegments(const std::string &text, std::size_t lineStart, std::size_t visibleEnd,
                       const std::vector<ScriptRun> &scriptRuns,
                       const std::vector<BbifInlineRun> &inlineRuns,
                       const std::vector<BbifStyleEntry> &styles,
                       const BlockTypography &typo, const std::string &fontId,
                       const std::string &language, ITextShaper *shaper,
                       std::vector<LayoutRun> *outRuns, int *outWidthPx)
{
    outRuns->clear();
    *outWidthPx = 0;
    if (visibleEnd <= lineStart || shaper == 0) {
        return true;
    }
    std::vector<StyledSegment> segs;
    splitBySubRange(text, lineStart, visibleEnd, scriptRuns, inlineRuns, styles, typo, &segs);
    if (segs.empty()) {
        return true;
    }
    std::vector<unsigned char> levels;
    levels.reserve(segs.size());
    for (std::size_t i = 0; i < segs.size(); ++i) {
        levels.push_back(segs[i].bidiLevel);
    }
    std::vector<std::size_t> visualOrder;
    reorderVisual(levels, &visualOrder);

    long cursorFixed = 0;
    for (std::size_t vi = 0; vi < visualOrder.size(); ++vi) {
        const StyledSegment &seg = segs[visualOrder[vi]];
        ShapeRequest req;
        req.fontId = fontId;
        req.pixelSize = typo.pixelSize;
        req.language = language;
        req.bold = seg.bold;
        req.italic = seg.italic;
        ShapedRun shaped;
        if (!shaper->shape(text, ScriptRun(seg.start, seg.length, seg.script, seg.bidiLevel),
                           req, &shaped)) {
            return false;
        }
        const long advFixed = shaped.totalAdvance();
        LayoutRun run;
        run.xPx = static_cast<int>(cursorFixed / 64);
        run.widthPx = static_cast<int>((advFixed + 63) / 64);
        run.fontIndex = shaped.fontIndex;
        run.pixelSize = typo.pixelSize;
        run.bold = seg.bold;
        run.italic = seg.italic;
        run.underline = seg.underline;
        run.strike = seg.strike;
        run.isLink = seg.isLink;
        run.glyphs.swap(shaped.glyphs);
        outRuns->push_back(run);
        cursorFixed += advFixed;
    }
    *outWidthPx = static_cast<int>((cursorFixed + 63) / 64);
    return true;
}

void justifyLineRuns(const std::string &text, int targetWidthPx, std::vector<LayoutRun> *runs,
                     int *lineWidthPx)
{
    if (targetWidthPx <= *lineWidthPx || runs->empty()) {
        return;
    }
    const int extraPx = targetWidthPx - *lineWidthPx;
    std::size_t spaceCount = 0;
    for (std::size_t r = 0; r < runs->size(); ++r) {
        const std::vector<ShapedGlyph> &glyphs = (*runs)[r].glyphs;
        for (std::size_t g = 0; g < glyphs.size(); ++g) {
            if (glyphs[g].cluster < text.size() && text[glyphs[g].cluster] == ' ') {
                ++spaceCount;
            }
        }
    }
    if (spaceCount == 0) {
        return;
    }
    const long extraFixed = static_cast<long>(extraPx) * 64L;
    const long perSpace = extraFixed / static_cast<long>(spaceCount);
    long rem = extraFixed % static_cast<long>(spaceCount);
    long shiftFixed = 0;
    for (std::size_t r = 0; r < runs->size(); ++r) {
        LayoutRun &run = (*runs)[r];
        run.xPx += static_cast<int>(shiftFixed / 64);
        long runAdded = 0;
        for (std::size_t g = 0; g < run.glyphs.size(); ++g) {
            if (run.glyphs[g].cluster < text.size() && text[run.glyphs[g].cluster] == ' ') {
                const long add = perSpace + (rem > 0 ? 1L : 0L);
                if (rem > 0) --rem;
                run.glyphs[g].xAdvance += add;
                runAdded += add;
                shiftFixed += add;
            }
        }
        run.widthPx += static_cast<int>(runAdded / 64);
    }
    *lineWidthPx = targetWidthPx;
}

void appendSubdividedChunks(const std::string &text, std::vector<std::size_t> *chunkBounds)
{
    chunkBounds->clear();
    chunkBounds->push_back(0);
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t target = pos + kMaxLayoutSubdivideBytes;
        if (target >= text.size()) {
            chunkBounds->push_back(text.size());
            break;
        }
        target = clampToClusterBoundary(text, target);
        if (target <= pos) {
            target = nextClusterBoundary(text, pos);
        }
        chunkBounds->push_back(target);
        pos = target;
    }
}

} // namespace

bool buildWrappedTextLines(const BbifBlockData &block, const std::vector<BbifStyleEntry> &styles,
                           const BlockTypography &typo, int contentWidth,
                           const std::string &fontId, const std::string &language,
                           IBidiAnalyzer *bidi, ILineBreakAnalyzer *lineBreaker,
                           ITextShaper *shaper, std::vector<LayoutLine> *outLines)
{
    if (shaper == 0 || outLines == 0) {
        return false;
    }
    outLines->clear();
    const std::string &text = block.text;
    std::vector<std::size_t> subBounds;
    appendSubdividedChunks(text, &subBounds);

    int yCursor = 0;
    bool firstLineOfBlock = true;
    for (std::size_t sb = 0; sb + 1 < subBounds.size(); ++sb) {
        const std::size_t rangeStart = subBounds[sb];
        const std::size_t rangeEnd = subBounds[sb + 1];
        const std::string slice = text.substr(rangeStart, rangeEnd - rangeStart);

        std::vector<ScriptRun> scriptRuns;
        if (!bidi || !bidi->analyze(slice, kLeftToRight, &scriptRuns)) {
            fallbackAnalyzeBidi(slice, &scriptRuns);
        }
        for (std::size_t i = 0; i < scriptRuns.size(); ++i) {
            scriptRuns[i].start += rangeStart;
        }

        std::vector<LineBreak> breaks;
        if (!lineBreaker || !lineBreaker->findBreaks(slice, &breaks) || breaks.empty()) {
            fallbackLineBreaks(slice, &breaks);
        }
        for (std::size_t i = 0; i < breaks.size(); ++i) {
            breaks[i].offset += rangeStart;
            if (breaks[i].offset > rangeEnd) {
                breaks[i].offset = rangeEnd;
            }
        }
        if (breaks.empty() || breaks.back().offset < rangeEnd) {
            breaks.push_back(LineBreak(rangeEnd, false));
        }

        std::size_t lineStart = rangeStart;
        std::size_t brkIdx = 0;
        while (lineStart < rangeEnd) {
            while (brkIdx < breaks.size() && breaks[brkIdx].offset <= lineStart) {
                ++brkIdx;
            }
            if (brkIdx >= breaks.size()) {
                // Defensive sentinel if a custom analyzer returned unsorted or short breaks.
                breaks.push_back(LineBreak(rangeEnd, false));
                brkIdx = breaks.size() - 1;
            }
            const int leftIndent = typo.indentPx + (firstLineOfBlock ? typo.firstLineIndentPx : 0);
            const int availPx = contentWidth - leftIndent > 1 ? contentWidth - leftIndent : 1;

            // Binary-search / step over break opportunities to fit within availPx.
            std::size_t fitIdx = brkIdx;
            std::size_t mandatoryIdx = breaks.size();
            for (std::size_t i = brkIdx; i < breaks.size(); ++i) {
                if (breaks[i].mandatory) {
                    mandatoryIdx = i;
                    break;
                }
            }
            const std::size_t limitIdx = mandatoryIdx < breaks.size() ? mandatoryIdx : breaks.size() - 1;
            std::size_t lo = brkIdx;
            std::size_t hi = limitIdx;
            fitIdx = brkIdx;
            std::vector<LayoutRun> bestRuns;
            int bestWidth = 0;
            bool foundFit = false;
            while (lo <= hi && lo < breaks.size()) {
                const std::size_t mid = lo + (hi - lo) / 2;
                const std::size_t visEnd = trimTrailingWhitespaceEnd(text, lineStart, breaks[mid].offset);
                std::vector<LayoutRun> candRuns;
                int candWidth = 0;
                if (!shapeLineSegments(text, lineStart, visEnd, scriptRuns, block.inlineRuns,
                                       styles, typo, fontId, language, shaper,
                                       &candRuns, &candWidth)) {
                    return false;
                }
                if (candWidth <= availPx) {
                    fitIdx = mid;
                    bestRuns.swap(candRuns);
                    bestWidth = candWidth;
                    foundFit = true;
                    lo = mid + 1;
                } else {
                    if (mid == 0) break;
                    hi = mid - 1;
                }
            }

            std::size_t lineEnd = fitIdx < breaks.size() ? breaks[fitIdx].offset : rangeEnd;
            bool wasMandatory = fitIdx < breaks.size() ? breaks[fitIdx].mandatory : false;
            if (!foundFit) {
                // Single unbreakable word exceeds availPx: split cleanly at cluster boundary.
                std::size_t cLo = nextClusterBoundary(text, lineStart);
                std::size_t cHi = lineEnd;
                std::size_t bestCluster = cLo <= cHi ? cLo : cHi;
                while (cLo <= cHi) {
                    const std::size_t cMid = clampToClusterBoundary(text, cLo + (cHi - cLo) / 2);
                    const std::size_t tryEnd = cMid > lineStart ? cMid : nextClusterBoundary(text, lineStart);
                    std::vector<LayoutRun> candRuns;
                    int candWidth = 0;
                    if (!shapeLineSegments(text, lineStart, tryEnd, scriptRuns, block.inlineRuns,
                                           styles, typo, fontId, language, shaper,
                                           &candRuns, &candWidth)) {
                        return false;
                    }
                    if (candWidth <= availPx || tryEnd == nextClusterBoundary(text, lineStart)) {
                        bestCluster = tryEnd;
                        bestRuns.swap(candRuns);
                        bestWidth = candWidth;
                        if (tryEnd >= cHi) break;
                        cLo = nextClusterBoundary(text, tryEnd);
                    } else {
                        if (tryEnd <= cLo) break;
                        cHi = previousClusterBoundary(text, tryEnd);
                    }
                }
                lineEnd = bestCluster;
                wasMandatory = false;
            } else {
                brkIdx = fitIdx + 1;
            }
            if (lineEnd <= lineStart) {
                lineEnd = nextClusterBoundary(text, lineStart);
                if (lineEnd <= lineStart) {
                    lineEnd = lineStart + 1;
                }
            }

            const bool isLastLineOfParagraph = (lineEnd >= text.size()) || wasMandatory;
            if (typo.align == kBbifAlignJustify && !isLastLineOfParagraph && bestWidth > 0) {
                justifyLineRuns(text, availPx, &bestRuns, &bestWidth);
            }

            int xOffset = leftIndent;
            if (typo.align == kBbifAlignCenter && availPx > bestWidth) {
                xOffset += (availPx - bestWidth) / 2;
            } else if (typo.align == kBbifAlignRight && availPx > bestWidth) {
                xOffset += (availPx - bestWidth);
            }

            LayoutLine line;
            line.blockId = block.blockId;
            line.chapterIndex = block.chapterIndex;
            line.startCodepoint = static_cast<unsigned long>(codepointIndexForByte(text, lineStart));
            const unsigned long endCp = static_cast<unsigned long>(codepointIndexForByte(text, lineEnd));
            line.codepointCount = endCp > line.startCodepoint ? (endCp - line.startCodepoint) : 0UL;
            line.yOffsetPx = yCursor;
            line.heightPx = typo.lineHeightPx;
            line.baselinePx = typo.ascentPx;
            line.xOffsetPx = xOffset;
            line.widthPx = bestWidth;
            line.fontPixelSize = typo.pixelSize;
            line.isDegradedNotice = typo.isDegradedNotice;
            line.hasBullet = firstLineOfBlock && typo.hasBullet;
            line.bulletIndentPx = typo.indentPx;
            line.runs.swap(bestRuns);
            outLines->push_back(line);

            yCursor += typo.lineHeightPx;
            lineStart = lineEnd;
            firstLineOfBlock = false;
        }
    }
    return true;
}

} // namespace core
} // namespace berryreader

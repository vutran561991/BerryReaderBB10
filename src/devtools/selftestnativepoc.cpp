#include "selftestnativepoc.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QStringList>

#include "core/textshaping.h"
#include "platform/cpurendersurface.h"
#include "platform/gpurendersurface.h"
#include "platform/harfbuzzshaper.h"
#include "platform/icutextanalyzer.h"
#include "selftestcase.h"
#include "selftestcases.h"

using namespace berryreader::core;

namespace {

// "Việt Nam " + Hebrew "shalom" + " " + Arabic "arabi" + " 123".
const char *const kMixedText =
    "Vi\xE1\xBB\x87t Nam \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D \xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A 123";

/** Empty when the core helpers behave on the Vietnamese reference text. */
QString checkCoreText(QStringList *notes)
{
    const std::string text = vietnameseReferenceText().toUtf8().constData();
    const std::size_t count = codepointCount(text);
    if (count != static_cast<std::size_t>(vietnameseReferenceText().size())) {
        return QString("code points %1, QString length %2").arg(count).arg(vietnameseReferenceText().size());
    }
    // Decomposed "Việt": no boundary may fall between the e and its two marks.
    const std::string decomposed = "Vie\xCC\xA3\xCC\x82t";
    if (nextClusterBoundary(decomposed, 2) != 7 || clampToClusterBoundary(decomposed, 5) != 2) {
        return "a cluster boundary splits a stacked Vietnamese mark";
    }
    std::vector<unsigned short> units;
    std::vector<std::size_t> map;
    utf8ToUtf16(text, &units, &map);
    if (map.size() != units.size() + 1 || map.back() != text.size()) {
        return "UTF-16 map does not cover the text";
    }
    *notes << QString("core: %1 code points, %2 bytes, clusters keep marks").arg(count).arg(text.size());
    return QString();
}

/** Empty when ICU finds left-to-right Latin and right-to-left Hebrew and Arabic runs. */
QString checkBidi(QStringList *notes)
{
    IcuBidiAnalyzer bidi;
    std::vector<ScriptRun> runs;
    if (!bidi.analyze(kMixedText, kLeftToRight, &runs) || runs.empty()) {
        return "ICU bidi analysis failed";
    }
    bool latin = false;
    bool hebrew = false;
    bool arabic = false;
    std::size_t covered = 0;
    std::vector<unsigned char> levels;
    QStringList described;
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const ScriptRun &run = runs[i];
        if (run.start != covered) {
            return QString("run %1 starts at %2, expected %3").arg(i).arg(run.start).arg(covered);
        }
        covered = run.start + run.length;
        latin = latin || (run.script == scriptTag("Latn") && run.direction() == kLeftToRight);
        hebrew = hebrew || (run.script == scriptTag("Hebr") && run.direction() == kRightToLeft);
        arabic = arabic || (run.script == scriptTag("Arab") && run.direction() == kRightToLeft);
        levels.push_back(run.bidiLevel);
        described << QString("%1+%2 L%3").arg(run.start).arg(run.length).arg(run.bidiLevel);
    }
    if (covered != std::string(kMixedText).size() || !latin || !hebrew || !arabic) {
        return "unexpected runs: " + described.join(", ");
    }
    std::vector<std::size_t> visual;
    reorderVisual(levels, &visual);
    QStringList order;
    for (std::size_t i = 0; i < visual.size(); ++i) {
        order << QString::number(visual[i]);
    }
    *notes << QString("bidi: %1 runs (%2), visual order %3")
                  .arg(runs.size()).arg(described.join(", "), order.join(" "));
    return QString();
}

/** Empty when ICU line breaking finds the word breaks and a forced break. */
QString checkLineBreaks(QStringList *notes)
{
    IcuLineBreakAnalyzer breaker;
    const std::string text = "Thư viện\ncủa tôi";
    std::vector<LineBreak> breaks;
    if (!breaker.findBreaks(text, &breaks) || breaks.empty()) {
        return "ICU line breaking failed";
    }
    bool forced = false;
    for (std::size_t i = 0; i < breaks.size(); ++i) {
        forced = forced || breaks[i].mandatory;
        if (!isClusterBoundary(text, breaks[i].offset)) {
            return QString("line break at %1 splits a cluster").arg(breaks[i].offset);
        }
    }
    if (!forced || breaks.back().offset != text.size()) {
        return "no forced break after the line feed, or the end is missing";
    }
    *notes << QString("line breaks: %1 opportunities, forced break found").arg(breaks.size());
    return QString();
}

/** Clusters of an RTL run must come in visual order (falling byte offsets). */
bool clustersFall(const ShapedRun &run)
{
    for (std::size_t i = 1; i < run.glyphs.size(); ++i) {
        if (run.glyphs[i].cluster > run.glyphs[i - 1].cluster) {
            return false;
        }
    }
    return true;
}

/**
 * Empty when HarfBuzz + FreeType shape the Vietnamese reference text with Literata without a
 * missing glyph, keep decomposed marks in their letter's cluster, and shape every run of the
 * mixed sample (Hebrew and Arabic through the Noto script fallbacks) without a missing glyph,
 * RTL runs in visual order.
 */
QString checkShaping(QStringList *notes)
{
    HarfBuzzShaper shaper((QCoreApplication::applicationDirPath() + "/assets/fonts").toUtf8().constData());
    if (shaper.fallbackFiles("literata").size() != 5 || shaper.fallbackFiles("no-such-font").size() != 5) {
        return "unexpected font fallback chain";
    }
    ShapeRequest request;
    request.fontId = "literata";
    request.pixelSize = 32;
    request.language = "vi";
    const std::string text = vietnameseReferenceText().toUtf8().constData();
    ShapedRun shaped;
    if (!shaper.shape(text, ScriptRun(0, text.size(), scriptTag("Latn"), 0), request, &shaped)) {
        return "HarfBuzz shaping failed: " + QString::fromUtf8(shaper.lastError().c_str());
    }
    if (shaped.glyphs.empty() || shaped.hasMissingGlyph() || shaped.fontIndex != 0 ||
        shaped.totalAdvance() <= 0) {
        return QString("Vietnamese text: %1 glyphs, font %2, missing glyph %3")
            .arg(shaped.glyphs.size()).arg(shaped.fontIndex).arg(shaped.hasMissingGlyph() ? 1 : 0);
    }
    *notes << QString("shaping: Vietnamese reference %1 glyphs, advance %2 px at 32 px, no missing glyph")
                  .arg(shaped.glyphs.size()).arg(shaped.totalAdvance() / 64);

    // "Việt" with e + U+0323 + U+0302: the marks belong to the cluster of the e (byte 2).
    const std::string decomposed = "Vie\xCC\xA3\xCC\x82t";
    if (!shaper.shape(decomposed, ScriptRun(0, decomposed.size(), scriptTag("Latn"), 0), request, &shaped) ||
        shaped.hasMissingGlyph()) {
        return "decomposed Vietnamese could not be shaped without a missing glyph";
    }
    for (std::size_t i = 0; i < shaped.glyphs.size(); ++i) {
        const std::size_t c = shaped.glyphs[i].cluster;
        if (c != 0 && c != 1 && c != 2 && c != 7) {
            return QString("a combining mark got its own cluster (%1)").arg(c);
        }
    }
    *notes << QString("shaping: decomposed e + dot below + circumflex -> %1 glyphs, one cluster")
                  .arg(shaped.glyphs.size());

    IcuBidiAnalyzer bidi;
    std::vector<ScriptRun> runs;
    if (!bidi.analyze(kMixedText, kLeftToRight, &runs)) {
        return "ICU bidi analysis failed before shaping";
    }
    QStringList described;
    for (std::size_t i = 0; i < runs.size(); ++i) {
        if (!shaper.shape(kMixedText, runs[i], request, &shaped)) {
            return "mixed text run could not be shaped: " + QString::fromUtf8(shaper.lastError().c_str());
        }
        if (runs[i].direction() == kRightToLeft && !clustersFall(shaped)) {
            return QString("RTL run %1 is not in visual order").arg(i);
        }
        if (shaped.glyphs.empty() || shaped.hasMissingGlyph()) {
            return QString("mixed text run %1 (level %2) has a missing glyph with font %3")
                .arg(i).arg(runs[i].bidiLevel).arg(shaped.fontIndex);
        }
        described << QString("run %1 L%2 font %3, %4 glyphs").arg(i).arg(runs[i].bidiLevel)
                         .arg(shaped.fontIndex).arg(shaped.glyphs.size());
    }
    *notes << "shaping mixed text (Hebrew and Arabic through the script fallbacks): " +
              described.join(", ");
    return QString();
}

/** Draws a frame off screen; empty when the pixels are right and present needs a control. */
QString checkSurface(IRenderSurface *surface, QStringList *notes)
{
    const QString name = surface->backendName();
    if (surface->resize(kMaxSurfaceSide + 1, 10)) {
        return name + ": accepted an oversized frame";
    }
    if (!surface->resize(64, 32)) {
        return name + ": resize failed: " + surface->lastError();
    }
    PixelCanvas *canvas = surface->beginFrame();
    if (!canvas) {
        return name + ": no frame";
    }
    canvas->clear(RenderColor(255, 255, 255));
    const unsigned char coverage[4] = { 255, 255, 255, 255 };
    canvas->blendMask(10, 10, coverage, 2, 2, 2, RenderColor(0, 0, 0));
    if (canvas->pixelAt(11, 11) != RenderColor(0, 0, 0, 255) ||
        canvas->pixelAt(0, 0) != RenderColor(255, 255, 255, 255)) {
        return name + ": drawn pixels are wrong";
    }
    if (surface->presentFrame() != berryreader::core::kPresentFailed ||
        surface->lastError() != "not attached") {
        return name + ": presenting without a control did not report 'not attached'";
    }
    // Review fix (item 3): a paused surface accepts the frame but does not show it. The caller must
    // be able to tell that apart from a shown frame and from a refused one.
    surface->setPaused(true);
    if (surface->presentFrame() != berryreader::core::kPresentWaiting || !surface->hasWaitingFrame()) {
        return name + ": a paused surface did not report the frame as waiting";
    }
    surface->setPaused(false);   // no control: nothing can be shown, the frame stays unseen
    if (surface->presentFrame() != berryreader::core::kPresentFailed) {
        return name + ": an unattached surface reported a frame as shown or waiting";
    }
    *notes << name + ": off-screen frame 64x32 drawn, present refused without a control, paused present reported as waiting";
    return QString();
}

class NativePocCase : public SelfTestCase
{
public:
    QString id() const { return "native-poc"; }
    QString englishName() const { return "Native rendering PoC: text analysis and surfaces"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Native rendering PoC"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks Vietnamese text handling, bidi and line breaks through ICU, shaping with HarfBuzz and FreeType, and draws a frame on the CPU and GPU surfaces off screen.");
    }

    SelfTestOutcome execute()
    {
        QStringList notes;
        QString error = checkCoreText(&notes);
        if (error.isEmpty()) {
            error = checkBidi(&notes);
        }
        if (error.isEmpty()) {
            error = checkLineBreaks(&notes);
        }
        if (error.isEmpty()) {
            error = checkShaping(&notes);
        }
        if (error.isEmpty()) {
            CpuRenderSurface cpu;
            error = checkSurface(&cpu, &notes);
        }
        if (error.isEmpty()) {
            GpuRenderSurface gpu;
            error = checkSurface(&gpu, &notes);
        }
        QString probe;
        if (error.isEmpty() && !GpuRenderSurface::probeDisplay(&probe)) {
            error = "GPU probe: " + probe;
        }
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, error + (notes.isEmpty() ? QString() : "; after: " + notes.join("; ")));
        }
        notes << "gpu probe: " + probe;
        notes << "on-screen ImageView/ForeignWindowControl display: device check (DEVICE_TESTING.md)";
        return SelfTestOutcome(kStatusPass, notes.join("; "));
    }
};

} // namespace

SelfTestCase *createNativePocSelfTest()
{
    return new NativePocCase();
}

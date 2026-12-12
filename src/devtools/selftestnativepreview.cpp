#include "selftestnativepreview.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>

#include "core/cachebudget.h"
#include "core/fontcatalog.h"
#include "platform/nativereaderengine.h"
#include "platform/sessiontoken.h"

namespace core = berryreader::core;

namespace {

QVariantMap draft(const QString &paper, const QString &spacing, int width, int height)
{
    QVariantMap params;
    params.insert("fontId", QString::fromLatin1(core::kDefaultFontId));
    params.insert("fontFile", QString());
    params.insert("fontSize", 20);
    params.insert("lineHeightPct", 140);
    params.insert("marginPx", 16);
    params.insert("align", QString::fromLatin1("left"));
    params.insert("paper", paper);
    params.insert("paperCustom", QString());
    params.insert("paragraphSpacing", spacing);
    params.insert("firstLineIndent", QString::fromLatin1("1em"));
    params.insert("width", width);
    params.insert("height", height);
    return params;
}

/** Everything the live reader exposes that a preview must leave alone. */
struct LiveState {
    unsigned long long glyph;
    unsigned long long layout;
    unsigned long long images;
    unsigned long long buffers;
    unsigned long long content;
    std::size_t windows;
    unsigned long diskHits;
    unsigned long diskRebuilds;
    unsigned long preloadedFrames;
};

LiveState liveState(const NativeReaderEngine &engine)
{
    LiveState s;
    s.glyph = engine.cacheUsedBytes(core::kCacheGlyph);
    s.layout = engine.cacheUsedBytes(core::kCacheLayout);
    s.images = engine.cacheUsedBytes(core::kCacheImages);
    s.buffers = engine.cacheUsedBytes(core::kCacheBuffers);
    s.content = engine.cacheUsedBytes(core::kCacheContent);
    s.windows = engine.cachedWindowCount();
    s.diskHits = engine.diskHits();
    s.diskRebuilds = engine.diskRebuilds();
    s.preloadedFrames = static_cast<unsigned long>(engine.preloadedFrameCount());
    return s;
}

bool sameLiveState(const LiveState &a, const LiveState &b)
{
    return a.glyph == b.glyph && a.layout == b.layout && a.images == b.images &&
           a.buffers == b.buffers && a.content == b.content && a.windows == b.windows &&
           a.diskHits == b.diskHits && a.diskRebuilds == b.diskRebuilds &&
           a.preloadedFrames == b.preloadedFrames;
}

bool samePosition(const QVariantMap &a, const QVariantMap &b)
{
    const char *const keys[] = { "blockId", "codepointOffset", "spineIndex", "page", "pages",
                                 "permille", "width", "height" };
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        if (a.value(keys[i]) != b.value(keys[i])) {
            return false;
        }
    }
    return true;
}

/** True when the frame is not one flat colour (text was drawn). */
bool hasInk(const QByteArray &pixels)
{
    if (pixels.size() < 8) {
        return false;
    }
    for (int i = 4; i + 4 <= pixels.size(); i += 4) {
        if (qstrncmp(pixels.constData(), pixels.constData() + i, 4) != 0) {
            return true;
        }
    }
    return false;
}

} // namespace

QString checkStylePreview(const QString &root, QStringList *notes)
{
    const QString fonts = QCoreApplication::applicationDirPath() + "/assets/fonts";
    SessionToken session(1);
    NativeReaderEngine engine(root + "/preview", fonts, &session);
    PreviewProbe probe;
    QObject::connect(&engine, SIGNAL(stylePreviewRendered(int, QByteArray, int, int)),
                     &probe, SLOT(onPreview(int, QByteArray, int, int)));
    QObject::connect(&engine, SIGNAL(frameRendered(int, QByteArray, QVariantMap)),
                     &probe, SLOT(onFrame(int, QByteArray, QVariantMap)));

    // The live page the preview must leave alone.
    engine.openSample(session.current());
    engine.repaint(session.current());
    if (probe.frames < 1 || probe.framePixels.isEmpty()) {
        return "the sample page did not open for the preview test";
    }
    const QByteArray liveFrame = probe.framePixels;
    const QVariantMap liveMeta = probe.frameMeta;
    const LiveState before = liveState(engine);
    const unsigned long paintedBefore = engine.framesPainted();

    // 1. A draft gives one bounded frame with text on it.
    engine.setLatestPreviewSerial(1);
    engine.renderStylePreview(1, draft("classic", "compact", 560, 240));
    if (probe.previews != 1 || probe.previewSerial != 1 || probe.previewWidth != 560 ||
        probe.previewHeight != 240 || probe.previewPixels.size() != 560 * 240 * 4) {
        return "the preview did not give exactly one 560 x 240 frame";
    }
    if (!hasInk(probe.previewPixels)) {
        return "the preview frame is one flat colour (no text was drawn)";
    }
    const QByteArray classicCompact = probe.previewPixels;

    // 2. Another paper and another spacing change the frame (colour and layout are both drafts).
    engine.setLatestPreviewSerial(2);
    engine.renderStylePreview(2, draft("night", "compact", 560, 240));
    if (probe.previews != 2 ||
        qstrncmp(probe.previewPixels.constData(), classicCompact.constData(), 4) == 0) {
        return "a different paper did not change the preview background";
    }
    engine.setLatestPreviewSerial(3);
    engine.renderStylePreview(3, draft("classic", "open", 560, 240));
    if (probe.previews != 3 || probe.previewPixels == classicCompact) {
        return "a different paragraph spacing did not change the preview";
    }

    // 3. An oversized request is bounded: each side and the whole frame (1 MiB).
    engine.setLatestPreviewSerial(4);
    engine.renderStylePreview(4, draft("classic", "normal", 4000, 4000));
    if (probe.previews != 4 || probe.previewPixels.size() > NativeReaderEngine::kPreviewMaxBytes ||
        probe.previewWidth > NativeReaderEngine::kPreviewMaxSide ||
        probe.previewHeight > NativeReaderEngine::kPreviewMaxSide ||
        probe.previewPixels.size() != probe.previewWidth * probe.previewHeight * 4) {
        return "an oversized preview request was not bounded to 1 MiB";
    }
    const int boundedBytes = probe.previewPixels.size();

    // 4. A request that is no longer the newest emits nothing (replaced or cancelled).
    engine.setLatestPreviewSerial(6);
    engine.renderStylePreview(5, draft("classic", "normal", 560, 240));
    engine.setLatestPreviewSerial(7);              // cancelPreview() bumps the serial like this
    engine.renderStylePreview(6, draft("classic", "normal", 560, 240));
    if (probe.previews != 4) {
        return "an obsolete preview request still emitted a frame";
    }

    // 5. The live reader is exactly as it was: same budgets and position, a page frame equal
    //    byte for byte, and nothing was painted for the page by the preview.
    const LiveState after = liveState(engine);
    if (!sameLiveState(before, after)) {
        return "a preview changed the live cache budgets or windows";
    }
    if (engine.framesPainted() != paintedBefore) {
        return "a preview painted a page frame of the live reader";
    }
    engine.repaint(session.current());
    if (!samePosition(liveMeta, probe.frameMeta) || probe.framePixels != liveFrame) {
        return "the reading page or its position changed after previews";
    }

    // 6. With no book open the preview still works (the Sheet may open from Settings).
    session.advance();
    engine.closeBook(session.current());
    engine.setLatestPreviewSerial(8);
    engine.renderStylePreview(8, draft("warm", "normal", 560, 240));
    if (probe.previews != 5 || probe.previewSerial != 8 || !hasInk(probe.previewPixels)) {
        return "the preview did not work with no book open";
    }
    engine.shutdown();
    *notes << QString("style preview bounded (%1 bytes for an oversized request), obsolete "
                      "requests dropped, live page and caches unchanged").arg(boundedBytes);
    return QString();
}

// Style preview plumbing of NativeReaderViewport (UI thread; split from
// nativereaderviewport.cpp to keep each translation unit small). The preview never goes through
// the reading surface, the input queue or the book session: it is one lowest-priority job per
// request, and only the newest request is ever shown.
#include "nativereaderviewport.h"

#include "core/fontcatalog.h"
#include "nativereaderengine.h"

namespace core = berryreader::core;

namespace {

/** A request that keeps yielding to reader work is given up after this many resubmits. */
const int kMaxPreviewRetries = 5;

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

} // namespace

void NativeReaderViewport::renderStylePreview(const core::ReaderStyle &style,
                                              const core::FontSelection &font, int width,
                                              int height)
{
    const core::ReaderStyle clamped = core::clampReaderStyle(style);
    const core::FontSelection selection = core::safeFontSelection(font);
    // A new serial makes every older request obsolete: a queued one becomes a no-op and a
    // running one stops at its next checkpoint (the engine reads the atomic, not the queue).
    m_previewSerial = (m_previewSerial % 1000000) + 1;
    m_engine->setLatestPreviewSerial(m_previewSerial);
    m_previewRetries = 0;

    QString customUrl;
    if (core::isCustomFontId(selection.fontId) && !selection.faces.empty()) {
        customUrl = fromUtf8(selection.faces[0].url);
    }
    QVariantMap params;
    params.insert("fontId", fromUtf8(selection.fontId));
    params.insert("fontFile", customUrl);
    params.insert("fontSize", clamped.fontSize);
    params.insert("lineHeightPct", clamped.lineHeightPct);
    params.insert("marginPx", clamped.marginPx);
    params.insert("align", fromUtf8(clamped.align));
    params.insert("paper", fromUtf8(clamped.paper));
    params.insert("paperCustom", fromUtf8(clamped.paperCustom));
    params.insert("paragraphSpacing", fromUtf8(clamped.paragraphSpacing));
    params.insert("firstLineIndent", fromUtf8(clamped.firstLineIndent));
    params.insert("width", width);
    params.insert("height", height);
    m_previewParams = params;
    submitPreview();
}

void NativeReaderViewport::submitPreview()
{
    // Lowest priority, one group: a newer request replaces the waiting one, and a visible job of
    // the reader cancels it (speculative). It is independent of the book session, so it also
    // runs with no book open.
    submitCommand("renderStylePreview", core::kPrioIdle, m_previewSerial, m_previewParams,
                  QVariant(), kGroupPreview, core::kTaskKeepWhenStale);
}

void NativeReaderViewport::onStylePreviewSkipped(int serial)
{
    // The preview yielded to reader work and drew nothing. The single worker runs by priority, so
    // a job submitted now starts only after that work: one resubmit heals the empty preview. The
    // cap bounds it when the reader keeps the worker busy; the style preview is then simply stale.
    if (serial != m_previewSerial || m_previewParams.isEmpty() ||
        m_previewRetries >= kMaxPreviewRetries) {
        return;
    }
    ++m_previewRetries;
    submitPreview();
}

void NativeReaderViewport::cancelStylePreview()
{
    m_previewSerial = (m_previewSerial % 1000000) + 1;
    m_engine->setLatestPreviewSerial(m_previewSerial);
    m_previewParams.clear();
}

void NativeReaderViewport::onStylePreviewRendered(int serial, const QByteArray &rgbaPixels,
                                                  int width, int height)
{
    // An answer of a request that was replaced or cancelled while it travelled is dropped.
    if (serial != m_previewSerial) {
        return;
    }
    emit stylePreviewRendered(serial, rgbaPixels, width, height);
}

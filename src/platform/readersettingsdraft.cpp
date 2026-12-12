// Draft contract of ReaderSettings: the draft map of the Typography and Paper
// Sheets, the validated one-transaction commit and the style preview. Split from
// readersettings.cpp to keep each file under about 400 lines.
#include "readersettings.h"

#include <QtCore/QDebug>

#include <string>

#include "core/fontcatalog.h"
#include "core/paper.h"
#include "fontmanager.h"
#include "ireaderviewport.h"
#include "preferencerepository.h"
#include "stylepreview.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/** Reads an integer of a draft; false when the key holds something that is not a whole number. */
bool draftInt(const QVariantMap &draft, const char *key, int *out)
{
    const QVariantMap::const_iterator it = draft.constFind(QLatin1String(key));
    if (it == draft.constEnd()) {
        return true;   // missing: the committed value stays
    }
    bool ok = false;
    const int value = it.value().toInt(&ok);
    if (!ok) {
        return false;
    }
    *out = value;
    return true;
}

/** Reads a string of a draft into `out` when the key is present. */
void draftString(const QVariantMap &draft, const char *key, std::string *out)
{
    const QVariantMap::const_iterator it = draft.constFind(QLatin1String(key));
    if (it != draft.constEnd()) {
        *out = utf8(it.value().toString());
    }
}

QVariantMap commitResult(bool ok, bool persisted, const QString &error)
{
    QVariantMap result;
    result.insert("ok", ok);
    result.insert("persisted", persisted);
    result.insert("error", error);
    return result;
}

} // namespace

bool ReaderSettings::styleFromDraft(const QVariantMap &draft, core::ReaderStyle *style,
                                    QString *fontId, QString *controls, QString *error) const
{
    core::ReaderStyle next = m_style;   // a key missing from the draft keeps the committed value
    QString font = m_fontId;
    if (draft.contains(QLatin1String("font"))) {
        font = draft.value(QLatin1String("font")).toString();
        if (!core::isKnownFontId(utf8(font))) {
            *error = QLatin1String("unknownFont");
            return false;
        }
    }
    if (!draftInt(draft, "fontSize", &next.fontSize) ||
        !draftInt(draft, "lineHeight", &next.lineHeightPct) ||
        !draftInt(draft, "margin", &next.marginPx)) {
        *error = QLatin1String("invalidNumber");
        return false;
    }
    draftString(draft, "align", &next.align);
    draftString(draft, "paragraphSpacing", &next.paragraphSpacing);
    draftString(draft, "firstLineIndent", &next.firstLineIndent);
    draftString(draft, "paper", &next.paper);
    draftString(draft, "paperCustom", &next.paperCustom);
    const bool wantsCustom = core::paperFromStored(next.paper) == core::kPaperCustom;
    next = core::clampReaderStyle(next);
    // clampReaderStyle turns an unreadable custom pair into Classic; a commit says so instead.
    if (wantsCustom && next.paper != "custom") {
        *error = QLatin1String("paperNotReadable");
        return false;
    }
    next.paged = m_style.paged;
    // The positions are kept only when they reproduce the (canonical) pair that is committed; a
    // missing key keeps the stored positions, which are checked against the new pair as well.
    std::string wanted = utf8(m_paperControls);
    draftString(draft, "paperCustomControls", &wanted);
    int warmth = 0;
    int ink = 0;
    *controls = core::trustedCustomControls(wanted, next.paperCustom, &warmth, &ink)
                    ? QString::fromStdString(wanted)
                    : QString();
    *style = next;
    *fontId = font;
    return true;
}

QVariantMap ReaderSettings::currentDraft() const
{
    QVariantMap draft;
    draft.insert("font", m_fontId);
    draft.insert("fontSize", m_style.fontSize);
    draft.insert("lineHeight", m_style.lineHeightPct);
    draft.insert("margin", m_style.marginPx);
    draft.insert("align", QString::fromStdString(m_style.align));
    draft.insert("paragraphSpacing", QString::fromStdString(m_style.paragraphSpacing));
    draft.insert("firstLineIndent", QString::fromStdString(m_style.firstLineIndent));
    draft.insert("paper", QString::fromStdString(m_style.paper));
    draft.insert("paperCustom", QString::fromStdString(m_style.paperCustom));
    // Empty when the positions of the pair are not known; the Custom page then starts blank.
    draft.insert("paperCustomControls", m_paperControls);
    return draft;
}

QVariantMap ReaderSettings::commitStyle(const QVariantMap &draft)
{
    core::ReaderStyle style;
    QString fontId;
    QString controls;
    QString error;
    if (!styleFromDraft(draft, &style, &fontId, &controls, &error)) {
        return commitResult(false, false, error);
    }
    if (fontId == m_fontId && sameStyle(style, m_style) && controls == m_paperControls) {
        // Nothing to write or to lay out again; the stored values are the draft already.
        return commitResult(true, m_preferences != 0, QString());
    }
    bool persisted = false;
    if (!commit(style, fontId, controls, &persisted, &error)) {
        return commitResult(false, false, error);
    }
    return commitResult(true, persisted, QString());
}

void ReaderSettings::setStylePreview(StylePreview *preview)
{
    m_stylePreview = preview;
}

void ReaderSettings::previewStyle(const QVariantMap &draft)
{
    if (!m_viewportObj || !m_viewport) {
        return;
    }
    core::ReaderStyle style;
    QString fontId;
    QString controls;   // not needed to draw a preview
    QString error;
    if (!styleFromDraft(draft, &style, &fontId, &controls, &error)) {
        return;   // an invalid draft shows nothing new; Apply reports why
    }
    const int width = m_stylePreview ? m_stylePreview->width() : StylePreview::kDefaultWidth;
    const int height = m_stylePreview ? m_stylePreview->height() : StylePreview::kDefaultHeight;
    m_viewport->renderStylePreview(style, m_fonts->selectionFor(fontId), width, height);
}

void ReaderSettings::cancelPreview()
{
    if (m_viewportObj && m_viewport) {
        m_viewport->cancelStylePreview();
    }
    if (m_stylePreview) {
        m_stylePreview->release();
    }
}

QVariantMap ReaderSettings::customPaperFromControls(int warmth, int ink) const
{
    core::RenderColor background;
    core::RenderColor foreground;
    const int usedInk = core::customPaperFromControls(warmth, ink, &background, &foreground);
    QVariantMap result;
    result.insert("pair", QString::fromStdString(core::formatCustom(background, foreground)));
    result.insert("controls", QString::fromStdString(core::formatCustomControls(warmth, ink)));
    result.insert("ink", usedInk);
    result.insert("contrast", core::contrastRatio(background, foreground));
    result.insert("readable", core::isReadable(background, foreground));
    return result;
}

QVariantMap ReaderSettings::paperControlsFor(const QString &controlsText, const QString &pairText) const
{
    int warmth = 0;
    int ink = 0;
    QVariantMap result;
    const bool known = core::trustedCustomControls(utf8(controlsText), utf8(pairText), &warmth, &ink);
    result.insert("known", known);
    if (known) {
        result.insert("warmth", warmth);
        result.insert("ink", ink);
    }
    return result;
}

bool ReaderSettings::paperIsReadable(const QString &customText) const
{
    core::RenderColor background;
    core::RenderColor foreground;
    return core::parseCustom(utf8(customText), &background, &foreground) &&
           core::isReadable(background, foreground);
}

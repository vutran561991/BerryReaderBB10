#include "readersettings.h"

#include <QtCore/QDebug>

#include <string>

#include "core/fontcatalog.h"
#include "core/fontface.h"
#include "core/paper.h"
#include "fontmanager.h"
#include "governorcontrol.h"
#include "ireaderviewport.h"
#include "preferencerepository.h"

namespace core = berryreader::core;

namespace {

const char *const kKeyFont = "reader.font";
const char *const kKeyFontSize = "reader.fontSize";
const char *const kKeyLineHeight = "reader.lineHeight";
const char *const kKeyMargin = "reader.margin";
const char *const kKeyAlign = "reader.align";
const char *const kKeyParagraphSpacing = "reader.paragraphSpacing";
const char *const kKeyFirstLineIndent = "reader.firstLineIndent";
const char *const kKeyPaper = "reader.paper";
const char *const kKeyPaperCustom = "reader.paperCustom";
// Positions of the two Custom colours controls ("w=N;k=N"), written in the same transaction as
// reader.paperCustom. Only a hint for the controls: the colour is always the pair. Absent in
// databases of older builds (no migration; the controls then start blank).
const char *const kKeyPaperCustomControls = "reader.paperCustomControls";
// Read only, when reader.paper is absent (written by older builds); never written any more.
const char *const kKeyTheme = "reader.theme";
const char *const kKeyConfig = "reader.fontConfigKey";
const char *const kKeyNativeSurface = "reader.nativeSurface";
const char *const kKeyPerformanceProfile = "reader.performanceProfile";
const char *const kKeySmoothPageStep = "reader.smoothPageStep";
const char *const kKeyReopenLastBook = "reader.reopenLastBook";
// Missing key = page mode (FT1); only "off" means scroll mode.
const char *const kKeyPaged = "reader.paged";

// "#RRGGBB" of a core colour (alpha is ignored: the paper colours are opaque).
QString hexColor(const core::RenderColor &c)
{
    return QString::fromLatin1("#%1%2%3")
        .arg(int(c.red), 2, 16, QLatin1Char('0'))
        .arg(int(c.green), 2, 16, QLatin1Char('0'))
        .arg(int(c.blue), 2, 16, QLatin1Char('0'))
        .toUpper();
}

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString read(PreferenceRepository *preferences, const char *key)
{
    QString value;
    if (preferences) {
        preferences->get(QString::fromLatin1(key), &value);
    }
    return value;
}

} // namespace

ReaderSettings::ReaderSettings(IReaderViewport *viewport, FontManager *fonts, QObject *parent)
    : QObject(parent)
    , m_viewport(viewport)
    , m_viewportObj(viewport ? viewport->asQObject() : 0)
    , m_fonts(fonts)
    , m_preferences(0)
    , m_fontId(QString::fromLatin1(core::kDefaultFontId))
    , m_nativeSurface(QString::fromLatin1("cpu"))
    , m_performanceProfile(QString::fromLatin1("balanced"))
    , m_smoothPageStep(false)
    , m_reopenLastBook(false)
    , m_paged(true)
    , m_reopenAsked(false)
{
    connect(m_fonts, SIGNAL(fontsChanged()), this, SLOT(onFontsChanged()));
    connect(m_fonts, SIGNAL(fontRemoved(QString)), this, SLOT(onFontRemoved(QString)));
}

void ReaderSettings::initialize(PreferenceRepository *preferences)
{
    m_preferences = preferences;
    // reader.paper wins; a database written before it existed only has reader.theme (a legacy
    // id or, from an earlier version, a paper id), which readerStyleFromText maps.
    QString storedPaper = read(preferences, kKeyPaper);
    if (storedPaper.isEmpty()) {
        storedPaper = read(preferences, kKeyTheme);
    }
    m_style = core::readerStyleFromText(utf8(read(preferences, kKeyFontSize)),
                                        utf8(read(preferences, kKeyLineHeight)),
                                        utf8(read(preferences, kKeyMargin)),
                                        utf8(read(preferences, kKeyAlign)),
                                        utf8(storedPaper),
                                        utf8(read(preferences, kKeyParagraphSpacing)),
                                        utf8(read(preferences, kKeyFirstLineIndent)),
                                        utf8(read(preferences, kKeyPaperCustom)));
    // The stored positions count only when they reproduce the stored pair (trust check in core).
    m_paperControls.clear();
    {
        int warmth = 0;
        int ink = 0;
        const std::string controls = utf8(read(preferences, kKeyPaperCustomControls));
        if (core::trustedCustomControls(controls, m_style.paperCustom, &warmth, &ink)) {
            m_paperControls = QString::fromStdString(controls);
        }
    }
    m_storedKey = read(preferences, kKeyConfig);
    const QString font = read(preferences, kKeyFont);
    // An unknown or damaged value means the default reading font (Literata).
    if (core::isKnownFontId(utf8(font))) {
        m_fontId = font;
    }
    const QString storedSurface = read(preferences, kKeyNativeSurface);
    m_nativeSurface = (storedSurface == QLatin1String("gpu")) ? "gpu" : "cpu";
    const QString storedProfile = read(preferences, kKeyPerformanceProfile);
    m_performanceProfile = (storedProfile == QLatin1String("eco")) ? "eco" : "balanced";
    m_smoothPageStep = (read(preferences, kKeySmoothPageStep) == QLatin1String("on"));
    m_reopenLastBook = (read(preferences, kKeyReopenLastBook) == QLatin1String("on"));
    m_paged = (read(preferences, kKeyPaged) != QLatin1String("off"));
    // Numbers and fixed ids only: m_fontId may be a user font file name, so it is not logged.
    qDebug() << "[settings] reading size" << m_style.fontSize << "line"
             << m_style.lineHeightPct << "margin" << m_style.marginPx << "align"
             << QString::fromStdString(m_style.align) << "paper"
             << QString::fromStdString(m_style.paper) << "surface" << m_nativeSurface << "profile" << m_performanceProfile;
    apply();
}

QString ReaderSettings::fontId() const { return m_fontId; }
QString ReaderSettings::fontName() const { return m_fonts->fontName(m_fontId); }
int ReaderSettings::fontSize() const { return m_style.fontSize; }
int ReaderSettings::lineHeight() const { return m_style.lineHeightPct; }
int ReaderSettings::margin() const { return m_style.marginPx; }
QString ReaderSettings::align() const { return QString::fromStdString(m_style.align); }
QString ReaderSettings::paper() const { return QString::fromStdString(m_style.paper); }
QString ReaderSettings::paperCustom() const { return QString::fromStdString(m_style.paperCustom); }
QString ReaderSettings::paperBackground() const
{
    return hexColor(core::paperColorsFor(m_style.paper, m_style.paperCustom).background);
}
QString ReaderSettings::paperForeground() const
{
    return hexColor(core::paperColorsFor(m_style.paper, m_style.paperCustom).foreground);
}
QString ReaderSettings::paperMuted() const
{
    return hexColor(core::paperColorsFor(m_style.paper, m_style.paperCustom).muted);
}
QString ReaderSettings::paragraphSpacing() const
{
    return QString::fromStdString(m_style.paragraphSpacing);
}
QString ReaderSettings::firstLineIndent() const
{
    return QString::fromStdString(m_style.firstLineIndent);
}
QString ReaderSettings::nativeSurface() const { return m_nativeSurface; }
QString ReaderSettings::performanceProfile() const { return m_performanceProfile; }
bool ReaderSettings::smoothPageStep() const { return m_smoothPageStep; }
bool ReaderSettings::reopenLastBook() const { return m_reopenLastBook; }
bool ReaderSettings::paged() const { return m_paged; }

void ReaderSettings::setFontId(const QString &fontId)
{
    if (!core::isKnownFontId(utf8(fontId))) {
        qWarning() << "[settings] unknown font id ignored";
        return;
    }
    update(m_style, fontId);
}

void ReaderSettings::setFontSize(int px)
{
    core::ReaderStyle style = m_style;
    style.fontSize = px;
    update(style, m_fontId);
}

void ReaderSettings::setLineHeight(int percent)
{
    core::ReaderStyle style = m_style;
    style.lineHeightPct = percent;
    update(style, m_fontId);
}

void ReaderSettings::setMargin(int px)
{
    core::ReaderStyle style = m_style;
    style.marginPx = px;
    update(style, m_fontId);
}

void ReaderSettings::setAlign(const QString &align)
{
    core::ReaderStyle style = m_style;
    style.align = utf8(align);
    update(style, m_fontId);
}

void ReaderSettings::setNativeSurface(const QString &surface)
{
    const QString norm = (surface == QLatin1String("gpu")) ? "gpu" : "cpu";
    if (norm == m_nativeSurface) {
        return;
    }
    m_nativeSurface = norm;
    store(kKeyNativeSurface, m_nativeSurface);
    qDebug() << "[settings] reader.nativeSurface" << m_nativeSurface;
    apply();
    emit changed();
}

void ReaderSettings::setPerformanceProfile(const QString &profile)
{
    const QString norm = (profile == QLatin1String("eco")) ? "eco" : "balanced";
    if (norm == m_performanceProfile) {
        return;
    }
    m_performanceProfile = norm;
    store(kKeyPerformanceProfile, m_performanceProfile);
    qDebug() << "[settings] reader.performanceProfile" << m_performanceProfile;
    apply();
    emit changed();
}

void ReaderSettings::setSmoothPageStep(bool on)
{
    if (on == m_smoothPageStep) {
        return;
    }
    m_smoothPageStep = on;
    store(kKeySmoothPageStep, on ? "on" : "off");
    qDebug() << "[settings] reader.smoothPageStep" << on;
    apply();
    emit changed();
}

void ReaderSettings::setReopenLastBook(bool on)
{
    if (on == m_reopenLastBook) {
        return;
    }
    m_reopenLastBook = on;
    store(kKeyReopenLastBook, on ? "on" : "off");
    qDebug() << "[settings] reader.reopenLastBook" << on;
    emit changed();
}

void ReaderSettings::setPaged(bool on)
{
    if (on == m_paged) {
        return;
    }
    m_paged = on;
    store(kKeyPaged, on ? "on" : "off");
    qDebug() << "[settings] reader.paged" << on;
    emit changed();  // no apply(): the reader page owns the viewport mode
}

bool ReaderSettings::takeReopenRequest()
{
    if (m_reopenAsked) {
        return false;
    }
    m_reopenAsked = true;
    return m_reopenLastBook;
}

bool ReaderSettings::sameStyle(const core::ReaderStyle &a, const core::ReaderStyle &b) const
{
    return a.fontSize == b.fontSize && a.lineHeightPct == b.lineHeightPct &&
           a.marginPx == b.marginPx && a.align == b.align && a.paper == b.paper &&
           a.paperCustom == b.paperCustom && a.paragraphSpacing == b.paragraphSpacing &&
           a.firstLineIndent == b.firstLineIndent;
}

void ReaderSettings::update(const core::ReaderStyle &raw, const QString &fontId)
{
    const core::ReaderStyle style = core::clampReaderStyle(raw);
    if (fontId == m_fontId && sameStyle(style, m_style)) {
        return;
    }
    // One transaction, as commitStyle(): a failed write keeps the old values (the single setters
    // return nothing, so the failure is only logged; the Sheets use commitStyle and report it).
    bool persisted = false;
    QString error;
    if (!commit(style, fontId, m_paperControls, &persisted, &error)) {
        qWarning() << "[settings] style not changed:" << error;
    }
}

bool ReaderSettings::commit(const core::ReaderStyle &style, const QString &fontId,
                            const QString &controls, bool *persisted, QString *error)
{
    // The key of what will really be shown (after the font fallback chain), computed in core
    // before anything is written, so it joins the same transaction.
    const std::string shownFont =
        core::safeFontSelection(m_fonts->selectionFor(fontId)).fontId;
    const QString configKey = QString::fromStdString(core::fontConfigKey(shownFont, style));
    *persisted = false;
    if (m_preferences) {
        QList<QPair<QString, QString> > items;
        items << qMakePair(QString::fromLatin1(kKeyFont), fontId)
              << qMakePair(QString::fromLatin1(kKeyFontSize), QString::number(style.fontSize))
              << qMakePair(QString::fromLatin1(kKeyLineHeight), QString::number(style.lineHeightPct))
              << qMakePair(QString::fromLatin1(kKeyMargin), QString::number(style.marginPx))
              << qMakePair(QString::fromLatin1(kKeyAlign), QString::fromStdString(style.align))
              << qMakePair(QString::fromLatin1(kKeyParagraphSpacing),
                           QString::fromStdString(style.paragraphSpacing))
              << qMakePair(QString::fromLatin1(kKeyFirstLineIndent),
                           QString::fromStdString(style.firstLineIndent))
              << qMakePair(QString::fromLatin1(kKeyPaper), QString::fromStdString(style.paper))
              << qMakePair(QString::fromLatin1(kKeyPaperCustom),
                           QString::fromStdString(style.paperCustom))
              << qMakePair(QString::fromLatin1(kKeyPaperCustomControls), controls)
              << qMakePair(QString::fromLatin1(kKeyConfig), configKey);
        QString dbError;
        if (!m_preferences->setMany(items, &dbError)) {
            // Rolled back by the repository: memory, preferences and the reader stay as they were.
            *error = QString::fromLatin1("saveFailed");
            qWarning() << "[settings] style write failed, nothing applied:" << dbError;
            return false;
        }
        *persisted = true;
    }
    const bool paged = m_style.paged;
    m_style = style;
    m_style.paged = paged;
    m_fontId = fontId;
    m_paperControls = controls;
    m_storedKey = configKey;
    // Numbers and fixed ids only: m_fontId may be a user font file name, so it is not logged.
    qDebug() << "[settings] style" << m_style.fontSize << m_style.lineHeightPct
             << m_style.marginPx << QString::fromStdString(m_style.align)
             << QString::fromStdString(m_style.paper)
             << QString::fromStdString(m_style.paragraphSpacing)
             << QString::fromStdString(m_style.firstLineIndent) << "persisted" << *persisted;
    apply();
    emit changed();
    return true;
}

void ReaderSettings::apply()
{
    // The same profile paces the processing queue: no separate library setting.
    GovernorControl::instance().setProfile(m_performanceProfile);
    if (!m_viewportObj || !m_viewport) {
        return;
    }
    m_viewport->setNativeSurface(m_nativeSurface);
    m_viewport->setPerformanceProfile(m_performanceProfile);
    m_viewport->setSmoothPageStep(m_smoothPageStep);
    const QString wanted = m_previewFontId.isEmpty() ? m_fontId : m_previewFontId;
    const core::FontSelection font = m_fonts->selectionFor(wanted);
    m_viewport->applyStyle(m_style);
    m_viewport->setFont(font);
    const QString key = m_viewport->fontConfigKey();
    // Not before the font list arrived: until then a custom font is unknown and the chain shows
    // Literata, so the key would be the Literata key and overwrite the stored key of the custom
    // font (RT-37). onFontsChanged() applies again once the list is loaded.
    if (m_previewFontId.isEmpty() && m_fonts->listLoaded() && key != m_storedKey) {
        // The key of what is really shown (after the fallback chain), not of the wish; written
        // only when it changed.
        store(kKeyConfig, key);
        m_storedKey = key;
    }
}

void ReaderSettings::store(const char *key, const QString &value)
{
    if (m_preferences) {
        m_preferences->set(QString::fromLatin1(key), value);
    }
}

void ReaderSettings::beginPreview(const QString &fontId)
{
    if (!core::isKnownFontId(utf8(fontId))) {
        return;
    }
    m_previewFontId = fontId;
    apply();
}

void ReaderSettings::endPreview()
{
    if (m_previewFontId.isEmpty()) {
        return;
    }
    m_previewFontId.clear();
    apply();
}

void ReaderSettings::onFontsChanged()
{
    // Which fonts are usable may have changed (first list, import, removal): apply the chain again.
    apply();
    emit changed();
}

void ReaderSettings::onFontRemoved(const QString &fontId)
{
    if (fontId == m_fontId) {
        // Removing the chosen font falls back cleanly to the default reading font.
        setFontId(QString::fromLatin1(core::kDefaultFontId));
    }
}

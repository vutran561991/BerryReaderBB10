#ifndef BERRYREADER_PLATFORM_READERSETTINGS_H
#define BERRYREADER_PLATFORM_READERSETTINGS_H

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

#include "core/readercommand.h"

class FontManager;
class IReaderViewport;
class PreferenceRepository;
class StylePreview;

/**
 * The reading style the user chose, QML context object `readerSettings`:
 * font (a stable font ID, never a path), font size, line spacing, margins, alignment and paper (the colours of the page).
 * Every change is stored in `preferences` (keys `reader.*`) and applied to the reader at once
 * through the reader viewport, which keeps it for the next page it lays out.
 *
 * The font the reader really uses is the wanted one after the fallback chain
 * (FontManager::selectionFor): a removed or damaged custom font falls back to Literata, then to
 * the system font. `reader.fontConfigKey` stores core::fontConfigKey of the font and layout
 * really used; the reading session stores the same key with every
 * position.
 *
 * A preview (beginPreview / endPreview) shows another font on the sample page without changing
 * the setting.
 *
 * Draft contract of the Typography and Paper Sheets: the Sheet holds a draft map
 * (keys font, fontSize, lineHeight, margin, align, paragraphSpacing, firstLineIndent, paper,
 * paperCustom, paperCustomControls). previewStyle() shows the draft on a fixed sample in the Sheet without touching the
 * reading page; commitStyle() validates it in core, writes every key in one preferences
 * transaction and only then applies it to the reader (one relayout). A failed write keeps the old
 * values in memory and in the reader and is reported, never shown as saved.
 *
 * Preferences are read once at start and written on a user action (one small statement on the
 * UI thread, as LanguageManager and MetadataLookup do); without a database the values live in
 * memory only.
 */
class ReaderSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString fontId READ fontId NOTIFY changed)
    /** Display name of the chosen font (translated for the system font). */
    Q_PROPERTY(QString fontName READ fontName NOTIFY changed)
    Q_PROPERTY(int fontSize READ fontSize NOTIFY changed)
    Q_PROPERTY(int lineHeight READ lineHeight NOTIFY changed)
    Q_PROPERTY(int margin READ margin NOTIFY changed)
    /** "book", "left" or "justify". */
    Q_PROPERTY(QString align READ align NOTIFY changed)
    /** "classic", "warm", "white", "night" or "custom". */
    Q_PROPERTY(QString paper READ paper NOTIFY changed)
    /** "bg=#RRGGBB;fg=#RRGGBB" (a readable pair) or empty. */
    Q_PROPERTY(QString paperCustom READ paperCustom NOTIFY changed)
    /**
     * The committed paper colours as "#RRGGBB", from the same core::paperColorsFor call the renderer
     * uses (custom pair included), so a chrome element drawn with them always matches the page.
     * paperMuted is the secondary text colour of the paper. Colour only: a change never reflows.
     */
    Q_PROPERTY(QString paperBackground READ paperBackground NOTIFY changed)
    Q_PROPERTY(QString paperForeground READ paperForeground NOTIFY changed)
    Q_PROPERTY(QString paperMuted READ paperMuted NOTIFY changed)
    /** "compact", "normal" or "open". */
    Q_PROPERTY(QString paragraphSpacing READ paragraphSpacing NOTIFY changed)
    /** "book", "none", "1em" or "1.5em". */
    Q_PROPERTY(QString firstLineIndent READ firstLineIndent NOTIFY changed)
    /** "cpu" (default) or "gpu". */
    Q_PROPERTY(QString nativeSurface READ nativeSurface NOTIFY changed)
    /** "balanced" (default) or "eco": preload window and slide animation of the native renderer. */
    Q_PROPERTY(QString performanceProfile READ performanceProfile NOTIFY changed)
    /** Animated page step in scroll mode of the native renderer; false (default) = jump at once. */
    Q_PROPERTY(bool smoothPageStep READ smoothPageStep NOTIFY changed)
    /** Open the book read last when the app starts (default off). Stored as reader.reopenLastBook. */
    Q_PROPERTY(bool reopenLastBook READ reopenLastBook NOTIFY changed)
    /** Page mode (default true) or scroll mode; the reader page applies it to the viewport. Stored as reader.paged. */
    Q_PROPERTY(bool paged READ paged NOTIFY changed)

public:
    ReaderSettings(IReaderViewport *viewport, FontManager *fonts, QObject *parent = 0);

    /** Reads the stored values (null: defaults, kept in memory) and applies them to the reader. */
    void initialize(PreferenceRepository *preferences);

    QString fontId() const;
    QString fontName() const;
    int fontSize() const;
    int lineHeight() const;
    int margin() const;
    QString align() const;
    QString paper() const;
    QString paperCustom() const;
    QString paperBackground() const;
    QString paperForeground() const;
    QString paperMuted() const;
    QString paragraphSpacing() const;
    QString firstLineIndent() const;
    QString nativeSurface() const;
    QString performanceProfile() const;
    bool smoothPageStep() const;
    bool reopenLastBook() const;
    bool paged() const;

    /** Chooses the reading font; an unknown ID is ignored. */
    Q_INVOKABLE void setFontId(const QString &fontId);
    /** Font size in CSS px (clamped to 12..60). */
    Q_INVOKABLE void setFontSize(int px);
    /** Line height in percent (clamped to 100..250). */
    Q_INVOKABLE void setLineHeight(int percent);
    /** Page margin in CSS px (clamped to 0..80). */
    Q_INVOKABLE void setMargin(int px);
    /** "book", "left" or "justify"; anything else is "book". */
    Q_INVOKABLE void setAlign(const QString &align);
    /** "cpu" (default) or "gpu"; anything else is "cpu". */
    Q_INVOKABLE void setNativeSurface(const QString &surface);
    /** "balanced" (default) or "eco"; anything else is "balanced". Stored as reader.performanceProfile. */
    Q_INVOKABLE void setPerformanceProfile(const QString &profile);
    /** Turns the animated page step on or off (default off). Stored as reader.smoothPageStep. */
    Q_INVOKABLE void setSmoothPageStep(bool on);
    /** Turns "reopen the last book at start" on or off (default off). Stored as reader.reopenLastBook. */
    Q_INVOKABLE void setReopenLastBook(bool on);
    /** Page mode on (default) or off = scroll mode. Stored as reader.paged; no viewport call here. */
    Q_INVOKABLE void setPaged(bool on);
    /**
     * True at most once per app run, and only when "reopen last book" is on: the start-up code
     * asks it once. The scene is rebuilt when the language changes; that must not reopen a book,
     * which is why the answer is remembered here and not in QML.
     */
    Q_INVOKABLE bool takeReopenRequest();

    /** Where preview frames are shown (not owned; the size of the frame comes from it). */
    void setStylePreview(StylePreview *preview);

    /** The committed style as a draft map (all keys of the draft contract). */
    Q_INVOKABLE QVariantMap currentDraft() const;
    /**
     * Validates a draft and commits it: numbers are clamped, unknown enum ids fall back to their
     * default (core::clampReaderStyle), an unknown font or an unreadable custom pair is refused;
     * keys missing from the draft keep their committed value. Every key (and the font config key)
     * is written in one transaction, then the reader is laid out once at the same anchor and
     * changed() is emitted once. On a failed write the transaction is rolled back, the old values
     * stay in memory and nothing is applied.
     * @return a map: `ok` (bool, the draft is committed), `persisted` (bool, the values are in the
     *         database; false without a database, where they live in memory only) and `error`
     *         (empty, or an untranslated code: "unknownFont", "invalidNumber",
     *         "paperNotReadable" or "saveFailed")
     */
    Q_INVOKABLE QVariantMap commitStyle(const QVariantMap &draft);
    /**
     * Shows the draft on a fixed sample text in the style preview, never on the reading page:
     * the engine paints it at the lowest priority and at most one frame is in flight (the newest
     * draft replaces a waiting one, no timer). An invalid draft is ignored.
     */
    Q_INVOKABLE void previewStyle(const QVariantMap &draft);
    /** Drops the waiting and running style preview and frees its frame. Safe without one. */
    Q_INVOKABLE void cancelPreview();

    /**
     * The pair of the Custom colours page: `warmth` and `ink` (0..100 each) become a resolved
     * background and text colour (core::customPaperFromControls; the ink is raised when needed so
     * the pair stays readable). The pair is what is drawn; the positions are stored next to it
     * (key reader.paperCustomControls) only so the controls can be shown again.
     * @return a map: `pair` ("bg=#RRGGBB;fg=#RRGGBB"), `controls` ("w=N;k=N", the clamped
     *         positions asked for), `ink` (the value really used), `contrast` (WCAG ratio, double)
     *         and `readable` (bool, ratio of at least 4.5)
     */
    Q_INVOKABLE QVariantMap customPaperFromControls(int warmth, int ink) const;
    /**
     * The control positions to show for a custom pair: the stored positions are trusted only when
     * the core formula reproduces exactly `pairText` from them (core::trustedCustomControls).
     * @return a map: `known` (bool) and, when known, `warmth` and `ink` (0..100). Not known (a pair
     *         saved before positions were stored, or positions that do not reproduce it): the
     *         page shows its controls blank until the user moves one; the colour is never changed
     *         by opening.
     */
    Q_INVOKABLE QVariantMap paperControlsFor(const QString &controlsText, const QString &pairText) const;
    /** True when `customText` is a well-formed custom pair whose text reads on its background (4.5:1). */
    Q_INVOKABLE bool paperIsReadable(const QString &customText) const;

    /** Shows `fontId` in the reader until endPreview(); the setting is not changed. */
    Q_INVOKABLE void beginPreview(const QString &fontId);
    /** Goes back to the chosen font. Safe to call without a preview. */
    Q_INVOKABLE void endPreview();

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void onFontsChanged();
    void onFontRemoved(const QString &fontId);

private:
    Q_DISABLE_COPY(ReaderSettings)

    void update(const berryreader::core::ReaderStyle &style, const QString &fontId);
    /** Reads a draft into a style and font (missing keys keep the committed value); false and an error code on refusal. */
    bool styleFromDraft(const QVariantMap &draft, berryreader::core::ReaderStyle *style,
                        QString *fontId, QString *controls, QString *error) const;
    /** True when two clamped styles are equal in every field except `paged`. */
    bool sameStyle(const berryreader::core::ReaderStyle &a, const berryreader::core::ReaderStyle &b) const;
    /** Writes the style in one transaction, then keeps and applies it; false (nothing changed) on a failed write. */
    bool commit(const berryreader::core::ReaderStyle &style, const QString &fontId,
                const QString &controls, bool *persisted, QString *error);
    void apply();
    void store(const char *key, const QString &value);

    IReaderViewport *m_viewport;
    QPointer<QObject> m_viewportObj;
    FontManager *m_fonts;
    PreferenceRepository *m_preferences;
    QPointer<StylePreview> m_stylePreview;
    berryreader::core::ReaderStyle m_style;  ///< Clamped; the mode lives in m_paged, applied by the reader page.
    QString m_fontId;                        ///< The wanted font (may fall back when applied).
    QString m_previewFontId;                 ///< Non-empty during a preview.
    /** reader.paperCustomControls: "w=N;k=N" when it reproduces m_style.paperCustom, else empty. */
    QString m_paperControls;
    QString m_storedKey;                     ///< reader.fontConfigKey as last read or written.
    QString m_nativeSurface;                 ///< "cpu" (default) or "gpu".
    QString m_performanceProfile;            ///< "balanced" (default) or "eco".
    bool m_smoothPageStep;                   ///< reader.smoothPageStep, default false.
    bool m_reopenLastBook;                   ///< reader.reopenLastBook, default false.
    bool m_paged;                            ///< reader.paged, default true (key absent = page mode).
    bool m_reopenAsked;                      ///< takeReopenRequest() already answered once.
};

#endif

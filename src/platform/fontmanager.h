#ifndef BERRYREADER_PLATFORM_FONTMANAGER_H
#define BERRYREADER_PLATFORM_FONTMANAGER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantList>

#include "core/fontface.h"

class FontWorker;

/**
 * The reading fonts of the app, QML context object
 * `fontManager`: the list the Fonts page shows, custom font import and removal, and the
 * font selection the reader declares (ReaderSettings asks selectionFor()).
 *
 * Fonts are referred to by stable IDs only (core/fontcatalog.h). Which fonts are usable is read
 * on the worker thread at start and after every change; until the first answer only the system
 * and built-in fonts are assumed usable, so a custom font falls back to Literata for that moment.
 *
 * Threading: this object lives on the UI thread and only holds strings;
 * every file and SQLite access runs on one worker QThread (FontWorker).
 */
class FontManager : public QObject
{
    Q_OBJECT
    /**
     * Fonts for the UI, in display order. Each entry: `fontId`, `name` (translated for the system
     * font and for an unnamed custom font), `kind` ("system", "builtin", "custom"), `available`,
     * `vietnamese`.
     */
    Q_PROPERTY(QVariantList fonts READ fonts NOTIFY fontsChanged)
    /** An import or removal is running (one at a time). */
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /** Result of the last import or removal, translated; empty when there is none. */
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)

public:
    explicit FontManager(const QString &storageRoot, QObject *parent = 0);
    /** Stops the worker thread after its current job. */
    ~FontManager();

    QVariantList fonts() const;
    bool busy() const;
    QString message() const;
    /**
     * True once the worker answered the first font listing. Before that, custom fonts are unknown
     * and selectionFor() falls back to Literata for them, so a key computed from it is provisional.
     */
    bool listLoaded() const;

    /** Imports a TTF/OTF file chosen in the picker. Refused (false) while busy. */
    Q_INVOKABLE bool importFont(const QString &path);
    /** Removes a custom font. Refused (false) while busy or for a built-in font. */
    Q_INVOKABLE bool removeFont(const QString &fontId);
    /** Display name of a font ID (translated for the system font); empty for an unknown ID. */
    Q_INVOKABLE QString fontName(const QString &fontId) const;

    /**
     * The font the reader uses for a wanted ID, after the fallback chain custom -> Literata ->
     * system over the fonts that are usable now (core::resolveFontId). Never fails: the system
     * font is the last resort.
     */
    berryreader::core::FontSelection selectionFor(const QString &fontId) const;

Q_SIGNALS:
    void fontsChanged();
    void busyChanged();
    void messageChanged();
    /** A custom font was removed; the reader setting must stop using it. */
    void fontRemoved(const QString &fontId);
    /** A custom font was imported. */
    void fontImported(const QString &fontId);

private Q_SLOTS:
    void onFontsLoaded(const QVariantList &fonts);
    void onImportFinished(int result, const QString &fontId);
    void onRemoveFinished(bool ok, const QString &fontId);

private:
    Q_DISABLE_COPY(FontManager)

    void setBusy(bool busy, const QString &message);
    static QString importText(int result);
    void setDefaultList();

    FontWorker *m_worker;
    QThread m_thread;
    QVariantList m_fonts;   ///< As listed by the worker (with `urls`), names translated.
    bool m_busy;
    bool m_listLoaded;      ///< The worker's first listing arrived (see listLoaded()).
    QString m_message;
};

#endif

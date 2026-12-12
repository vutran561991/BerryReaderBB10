#ifndef BERRYREADER_PLATFORM_LANGUAGEMANAGER_H
#define BERRYREADER_PLATFORM_LANGUAGEMANAGER_H

#include <QtCore/QObject>
#include <QtCore/QString>

class PreferenceRepository;
class QTranslator;
namespace bb { namespace cascades { class LocaleHandler; } }

/**
 * Owns the UI language: the stored setting ("system", "en", "vi"), the installed
 * QTranslator, and device language changes.
 *
 * English is the source language, so it needs no translator and is the fallback
 * whenever a translation is missing or fails to load. Qt 4 QML has no live
 * retranslation, so a language change emits retranslateRequired() and AppShell
 * rebuilds the scene.
 */
class LanguageManager : public QObject
{
    Q_OBJECT
    /** The user setting: "system", "en" or "vi". */
    Q_PROPERTY(QString setting READ setting NOTIFY settingChanged)
    /** The language actually shown: "en" or "vi". */
    Q_PROPERTY(QString uiLanguage READ uiLanguage NOTIFY settingChanged)

public:
    explicit LanguageManager(QObject *parent = 0);

    /**
     * Reads the stored setting and installs the matching translator. Call once at startup.
     *
     * The setting lives in the `preferences` table (key "ui.language"). When the table has
     * no value yet, the value an earlier version kept in QSettings is read once as a fallback
     * and copied into the table. With a null `preferences` (database failed to open) the
     * old QSettings storage is used for reading and writing.
     *
     * @param preferences repository on the UI thread's connection; not owned, must outlive this
     */
    void initialize(PreferenceRepository *preferences);

    QString setting() const;
    QString uiLanguage() const;

    /** Stores a new setting; emits retranslateRequired() when the shown language changes. */
    Q_INVOKABLE void setSetting(const QString &setting);

    /**
     * Native name of a book language code ("vi" gives the Vietnamese name, "en" gives "English").
     *
     * Trims the code and keeps the part before the first '-' or '_' ("pt-BR" -> "pt"). Only two or
     * three ASCII letters are looked up. Pure string and locale-table work (no file or network
     * I/O), so it is safe on the UI thread. Whether the device's locale data carries the native
     * name is not verified on a device.
     *
     * @param code language code as stored for the book (any text; book data is untrusted)
     * @return the native language name, or an empty string for an empty, unknown or non-language
     *         code (QLocale::C), or when the locale has no native name
     */
    Q_INVOKABLE QString languageName(const QString &code) const;

Q_SIGNALS:
    void settingChanged();
    void retranslateRequired();

private Q_SLOTS:
    void onSystemLanguageChanged();

private:
    /** Installs the translator for the current setting; returns true when uiLanguage changed. */
    bool applyLanguage();

    PreferenceRepository *m_preferences;
    QTranslator *m_translator;
    bb::cascades::LocaleHandler *m_localeHandler;
    QString m_setting;
    QString m_uiLanguage;
};

#endif

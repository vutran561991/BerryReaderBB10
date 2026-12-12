#include "languagemanager.h"

#include <bb/cascades/LocaleHandler>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QLocale>
#include <QtCore/QSettings>
#include <QtCore/QTranslator>

#include "core/languagecode.h"
#include "preferencerepository.h"

namespace {

const char *const kSettingsKey = "ui/language";           // legacy QSettings key
const char *const kPreferenceKey = "ui.language";         // preferences table key
const char *const kSettingsOrganization = "BerryReader";
const char *const kSettingsApplication = "BerryReader";
const char *const kQmBaseName = "BerryReader_";

// Compiled translations are packaged to app/native/qm (bar-descriptor.xml) and the
// executable lives in app/native, so resolve from the binary's directory instead of
// relying on the process working directory.
QString qmDirectory()
{
    return QCoreApplication::applicationDirPath() + "/qm";
}

} // namespace

LanguageManager::LanguageManager(QObject *parent)
    : QObject(parent)
    , m_preferences(0)
    , m_translator(new QTranslator(this))
    , m_localeHandler(new bb::cascades::LocaleHandler(this))
    , m_setting(berryreader::core::kLanguageSystem)
    , m_uiLanguage(berryreader::core::kLanguageEnglish)
{
    connect(m_localeHandler, SIGNAL(systemLanguageChanged()), this, SLOT(onSystemLanguageChanged()));
}

void LanguageManager::initialize(PreferenceRepository *preferences)
{
    m_preferences = preferences;
    QString stored;
    // A value in the table wins. A missing key (or an unreadable table) falls back to the
    // QSettings value of earlier versions. QSettings is created per use (not as a static)
    // so it never outlives the application.
    if (!m_preferences || !m_preferences->get(kPreferenceKey, &stored)) {
        stored = QSettings(kSettingsOrganization, kSettingsApplication)
                     .value(kSettingsKey).toString();
        if (m_preferences && !stored.isEmpty()) {
            m_preferences->set(kPreferenceKey, stored); // one-time move; the old value stays unread
        }
    }
    m_setting = QString::fromStdString(
        berryreader::core::normalizeLanguageSetting(stored.toStdString()));
    applyLanguage();
    qDebug() << "[i18n] setting" << m_setting << "ui" << m_uiLanguage
             << "system" << QLocale::system().name();
}

QString LanguageManager::setting() const
{
    return m_setting;
}

QString LanguageManager::uiLanguage() const
{
    return m_uiLanguage;
}

void LanguageManager::setSetting(const QString &setting)
{
    const QString normalized = QString::fromStdString(
        berryreader::core::normalizeLanguageSetting(setting.toStdString()));
    if (normalized == m_setting) {
        return;
    }
    m_setting = normalized;
    if (!m_preferences || !m_preferences->set(kPreferenceKey, m_setting)) {
        // No database (or the write failed): keep the old storage so the choice survives.
        QSettings settings(kSettingsOrganization, kSettingsApplication);
        settings.setValue(kSettingsKey, m_setting);
        settings.sync();
    }
    const bool changed = applyLanguage();
    qDebug() << "[i18n] setting changed to" << m_setting << "ui" << m_uiLanguage;
    emit settingChanged();
    if (changed) {
        emit retranslateRequired();
    }
}

QString LanguageManager::languageName(const QString &code) const
{
    QString language = code.trimmed();
    int cut = -1;
    for (int i = 0; i < language.size(); ++i) {
        if (language.at(i) == QLatin1Char('-') || language.at(i) == QLatin1Char('_')) {
            cut = i;
            break;
        }
    }
    if (cut >= 0) {
        language = language.left(cut);
    }
    // A language code is two or three ASCII letters; anything else is not looked up, so a long or
    // odd string from a book never reaches the locale parser (QLocale would also guess from it).
    if (language.size() < 2 || language.size() > 3) {
        return QString();
    }
    for (int i = 0; i < language.size(); ++i) {
        const ushort c = language.at(i).unicode();
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
            return QString();
        }
    }
    const QLocale locale(language.toLower());
    if (locale.language() == QLocale::C) {
        return QString();
    }
    return locale.nativeLanguageName();
}

void LanguageManager::onSystemLanguageChanged()
{
    qDebug() << "[i18n] system language changed to" << QLocale::system().name();
    if (m_setting == berryreader::core::kLanguageSystem && applyLanguage()) {
        emit settingChanged();
        emit retranslateRequired();
    }
}

bool LanguageManager::applyLanguage()
{
    const QString previous = m_uiLanguage;
    QString wanted = QString::fromStdString(berryreader::core::resolveUiLanguage(
        m_setting.toStdString(), QLocale::system().name().toStdString()));

    QCoreApplication::removeTranslator(m_translator);
    if (wanted != berryreader::core::kLanguageEnglish) {
        const QString directory = qmDirectory();
        if (m_translator->load(QString(kQmBaseName) + wanted, directory)) {
            QCoreApplication::installTranslator(m_translator);
            qDebug() << "[i18n] loaded translation" << wanted << "from" << directory;
        } else {
            // Missing .qm: fall back to the English source strings.
            qWarning() << "[i18n] translation not found for" << wanted << "in" << directory;
            wanted = berryreader::core::kLanguageEnglish;
        }
    }
    m_uiLanguage = wanted;
    return m_uiLanguage != previous;
}

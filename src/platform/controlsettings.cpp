#include "controlsettings.h"

#include <QtCore/QDebug>

#include <string>

#include "inputcontroller.h"
#include "preferencerepository.h"
#include "volumekeys.h"

namespace core = berryreader::core;

namespace {

const char *const kKeyControls = "input.controls";
// Text "on"/"off"; only "off" disables, so an older database (no key) keeps the keys ON.
const char *const kKeyVolumeKeys = "input.volumeKeysEnabled";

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

ControlSettings::ControlSettings(InputController *input, VolumeKeys *volumeKeys, QObject *parent)
    : QObject(parent)
    , m_input(input)
    , m_volumeKeys(volumeKeys)
    , m_volumeKeysEnabled(true)
    , m_preferences(0)
{
}

void ControlSettings::load(PreferenceRepository *preferences, core::ControlMap *map)
{
    *map = core::ControlMap::fromText(utf8(read(preferences, kKeyControls)));
}

bool ControlSettings::store(PreferenceRepository *preferences, const core::ControlMap &map)
{
    if (!preferences) {
        return false;
    }
    return preferences->set(QString::fromLatin1(kKeyControls),
                            QString::fromLatin1(map.toText().c_str()));
}

void ControlSettings::initialize(PreferenceRepository *preferences)
{
    m_preferences = preferences;
    load(preferences, &m_map);
    qDebug() << "[settings] controls" << QString::fromLatin1(m_map.toText().c_str());
    apply();
    m_volumeKeysEnabled = (read(preferences, kKeyVolumeKeys) != QLatin1String("off"));
    qDebug() << "[settings] input.volumeKeysEnabled" << m_volumeKeysEnabled;
    if (m_volumeKeys) {
        m_volumeKeys->setEnabled(m_volumeKeysEnabled);
    }
}

bool ControlSettings::volumeKeysEnabled() const
{
    return m_volumeKeysEnabled;
}

void ControlSettings::setVolumeKeysEnabled(bool on)
{
    if (on == m_volumeKeysEnabled) {
        return;
    }
    m_volumeKeysEnabled = on;
    // Ignored without a database, like the other setters: the value then lives in memory only.
    if (m_preferences) {
        m_preferences->set(QString::fromLatin1(kKeyVolumeKeys), on ? QLatin1String("on") : QLatin1String("off"));
    }
    qDebug() << "[settings] input.volumeKeysEnabled" << on;
    if (m_volumeKeys) {
        m_volumeKeys->setEnabled(on);
    }
    emit changed();
}

QVariantMap ControlSettings::actions() const
{
    QVariantMap map;
    for (int i = 0; i < core::kControlInputCount; ++i) {
        const core::ControlInput input = static_cast<core::ControlInput>(i);
        map.insert(QString::fromLatin1(core::controlInputName(input)),
                   QString::fromLatin1(core::readerActionName(m_map.actionFor(input))));
    }
    return map;
}

bool ControlSettings::defaultControls() const
{
    return m_map.isDefault();
}

void ControlSettings::setAction(const QString &input, const QString &action)
{
    core::ControlInput which = core::ControlSpace;
    core::ReaderAction what = core::ReaderActionNone;
    if (!core::controlInputFromName(utf8(input), &which) ||
        !core::readerActionFromName(utf8(action), &what)) {
        qWarning() << "[settings] unknown control ignored:" << input << action;
        return;
    }
    core::ControlMap map = m_map;
    map.set(which, what);
    update(map);
}

void ControlSettings::resetControls()
{
    update(core::ControlMap());
}

void ControlSettings::update(const core::ControlMap &map)
{
    if (map == m_map) {
        return;
    }
    m_map = map;
    store(m_preferences, m_map);
    qDebug() << "[settings] controls" << QString::fromLatin1(m_map.toText().c_str());
    apply();
    emit changed();
}

void ControlSettings::apply()
{
    // Takes effect on the next input: no restart.
    m_input->setControlMap(m_map);
}

#ifndef BERRYREADER_PLATFORM_CONTROLSETTINGS_H
#define BERRYREADER_PLATFORM_CONTROLSETTINGS_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

#include "core/controlmap.h"

class InputController;
class PreferenceRepository;
class VolumeKeys;

/**
 * Customizable controls, QML context object `controlSettings`: which reader
 * action each input gives (core::ControlMap: Space, Shift+Space, volume keys, the three tap
 * zones, swipes).
 *
 * A change is stored in `preferences` (key `input.controls`, the core::ControlMap text) and
 * handed at once to the InputController (the next input uses it), so nothing needs a restart.
 * Preferences are read once at start and written on a user action (one small statement on the
 * UI thread, as ReaderSettings does); without a database the values live in memory only.
 */
class ControlSettings : public QObject
{
    Q_OBJECT
    /** Input name -> action name for every input (core::controlInputName, readerActionName). */
    Q_PROPERTY(QVariantMap actions READ actions NOTIFY changed)
    /** True when every input has its default action. */
    Q_PROPERTY(bool defaultControls READ defaultControls NOTIFY changed)
    /** False when the volume buttons must not turn pages (key `input.volumeKeysEnabled`, default true). */
    Q_PROPERTY(bool volumeKeysEnabled READ volumeKeysEnabled NOTIFY changed)

public:
    /** `input` and `volumeKeys` are not owned and live as long as the application. */
    ControlSettings(InputController *input, VolumeKeys *volumeKeys, QObject *parent = 0);

    /** Reads the stored values (null: defaults, kept in memory) and applies them. */
    void initialize(PreferenceRepository *preferences);

    QVariantMap actions() const;
    bool defaultControls() const;
    bool volumeKeysEnabled() const;

    /**
     * Turns the volume buttons on or off as page keys; stored ("on"/"off") and applied to
     * VolumeKeys at once. The same value again writes nothing.
     */
    Q_INVOKABLE void setVolumeKeysEnabled(bool on);

    /**
     * Gives an input an action, by name ("tapCentre", "toggleChrome"). Unknown names are
     * ignored (logged); the same value again writes nothing.
     */
    Q_INVOKABLE void setAction(const QString &input, const QString &action);
    /** Every input back to its default action. */
    Q_INVOKABLE void resetControls();

    /**
     * Reads the stored controls (shared with the "controls" self-test). A missing or damaged
     * value gives the default for it (core::ControlMap::fromText).
     * @param preferences may be null: the defaults
     */
    static void load(PreferenceRepository *preferences, berryreader::core::ControlMap *map);
    /** Writes the controls. @return false when the write failed (logged by the repository) */
    static bool store(PreferenceRepository *preferences, const berryreader::core::ControlMap &map);

Q_SIGNALS:
    void changed();

private:
    Q_DISABLE_COPY(ControlSettings)

    void update(const berryreader::core::ControlMap &map);
    void apply();

    InputController *m_input;
    VolumeKeys *m_volumeKeys;
    bool m_volumeKeysEnabled;
    PreferenceRepository *m_preferences;
    berryreader::core::ControlMap m_map;
};

#endif

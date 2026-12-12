#ifndef BERRYREADER_VOLUMEKEYS_H
#define BERRYREADER_VOLUMEKEYS_H

#include <QtCore/QObject>
#include <bb/multimedia/MediaKey>

namespace bb {
namespace multimedia {
class MediaKeyWatcher;
}
}

/**
 * Experimental volume-key navigation.
 *
 * Wraps bb::multimedia::MediaKeyWatcher for VolumeUp/VolumeDown and re-emits
 * short presses as QML-friendly signals. Whether the system volume still
 * changes while the watcher is active is NOT verified; the device test must
 * record that.
 */
class VolumeKeys : public QObject
{
    Q_OBJECT
    /** When false, presses are logged but no navigation signal is emitted. */
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)

public:
    explicit VolumeKeys(QObject *parent = 0);

    bool enabled() const;
    void setEnabled(bool enabled);

signals:
    void enabledChanged(bool enabled);
    /** Volume Up short press while enabled. */
    void volumeUp();
    /** Volume Down short press while enabled. */
    void volumeDown();

private slots:
    void onShortPress(bb::multimedia::MediaKey::Type key);
    void onLongPress(bb::multimedia::MediaKey::Type key);

private:
    bool m_enabled;
};

#endif

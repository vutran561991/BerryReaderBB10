#include "volumekeys.h"

#include <bb/multimedia/MediaKeyWatcher>
#include <QtCore/QDebug>

using bb::multimedia::MediaKey;
using bb::multimedia::MediaKeyWatcher;

VolumeKeys::VolumeKeys(QObject *parent)
    : QObject(parent)
    , m_enabled(true)
{
    const MediaKey::Type keys[] = { MediaKey::VolumeUp, MediaKey::VolumeDown };
    for (unsigned i = 0; i < 2; ++i) {
        // Same construction and signals as BlackBerry's WebWorks MediaKeys plugin.
        MediaKeyWatcher *watcher = new MediaKeyWatcher(keys[i], this);
        bool ok = connect(watcher, SIGNAL(shortPress(bb::multimedia::MediaKey::Type)),
                          this, SLOT(onShortPress(bb::multimedia::MediaKey::Type)));
        ok = connect(watcher, SIGNAL(longPress(bb::multimedia::MediaKey::Type)),
                     this, SLOT(onLongPress(bb::multimedia::MediaKey::Type))) && ok;
        qDebug() << "[volume] watcher for key" << int(keys[i]) << "connected:" << ok;
    }
}

bool VolumeKeys::enabled() const
{
    return m_enabled;
}

void VolumeKeys::setEnabled(bool enabled)
{
    if (enabled != m_enabled) {
        m_enabled = enabled;
        qDebug() << "[volume] navigation enabled:" << enabled;
        emit enabledChanged(enabled);
    }
}

void VolumeKeys::onShortPress(MediaKey::Type key)
{
    qDebug() << "[volume] shortPress key" << int(key) << "enabled" << m_enabled;
    if (!m_enabled) {
        return;
    }
    if (key == MediaKey::VolumeUp) {
        emit volumeUp();
    } else if (key == MediaKey::VolumeDown) {
        emit volumeDown();
    }
}

void VolumeKeys::onLongPress(MediaKey::Type key)
{
    // Logged only: long press is left to the system (e.g. continuous volume change).
    qDebug() << "[volume] longPress key" << int(key);
}

// The B1 fix pattern (2026-12-01): QtQuick types through an aliased import only.
import bb.cascades 1.3
import QtQuick 1.0 as QtQuick

Page {
    id: page
    attachedObjects: [
        QtQuick.Connections {
            target: importer
            onFailed: page.titleBar.title = reason
        },
        QtQuick.Connections {
            target: OrientationSupport
            onOrientationChanged: debugLog.log("ui", "orientation " + orientation)
        },
        QtQuick.Timer {
            interval: 100
            repeat: false
            onTriggered: debugLog.log("ui", "tick")
        }
    ]
    QtQuick.Component.onDestruction: debugLog.log("ui", "gone")
}

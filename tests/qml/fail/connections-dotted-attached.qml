// expect: attached 'QtQuick.Component' has no member 'onFinished'
import bb.cascades 1.3
import QtQuick 1.0 as QtQuick

Page {
    attachedObjects: [
        QtQuick.Connections {
            target: importer
            onFailed: debugLog.log("ui", reason)
            QtQuick.Component.onFinished: debugLog.log("ui", "never")
        }
    ]
}

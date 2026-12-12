// expect: context object 'libraryQueue' has no signal 'noSuchSignal' (handler onNoSuchSignal)
// The aliased form is checked like any other type: the handlers of a Connections whose target
// is a C++ context object must name its signals.
import bb.cascades 1.3
import QtQuick 1.0 as QtQuick

Page {
    attachedObjects: [
        QtQuick.Connections {
            target: libraryQueue
            onNoSuchSignal: debugLog.log("ui", "never")
        }
    ]
}

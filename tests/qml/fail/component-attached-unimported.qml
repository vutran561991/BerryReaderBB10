// expect: 'Component' is not an attached object in the imported modules ('Component' is a QtQuick type
// The pattern of ReaderPage.qml before the B1 fix: the device log of 2026-11-30 21:07 showed
// "ReaderPage.qml:121:5: Non-existent attached object" for exactly this line.
import bb.cascades 1.3

Page {
    Component.onDestruction: debugLog.log("ui", "gone")
}

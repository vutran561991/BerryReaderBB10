// expect: unknown type 'Connections' (not in imported SDK modules) ('Connections' is a QtQuick type
// The pattern of main.qml, BookEditPage.qml, ReaderPage.qml and DevToolsPage.qml before the
// B1 fix (2026-12-01): Connections without a QtQuick import.
import bb.cascades 1.3

Page {
    id: page
    attachedObjects: [
        Connections {
            target: importer
            onFailed: page.titleBar.title = reason
        }
    ]
}

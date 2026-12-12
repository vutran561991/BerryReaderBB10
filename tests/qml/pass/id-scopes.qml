// Ids are per component scope: each ListItemComponent body has its own (a list item is created
// many times), so the same id in two of them, and in the page, is valid QML.
import bb.cascades 1.3
import QtQuick 1.0 as QtQuick

Page {
    Container {
        Label { id: item }
        ListView {
            listItemComponents: [
                ListItemComponent {
                    type: "a"
                    StandardListItem { id: item }
                },
                ListItemComponent {
                    type: "b"
                    StandardListItem { id: item }
                }
            ]
        }
    }
    attachedObjects: [
        QtQuick.Connections {
            target: importer
            onFailed: debugLog.log("ui", reason)
            QtQuick.Component.onDestruction: debugLog.log("ui", "gone")
        }
    ]
}

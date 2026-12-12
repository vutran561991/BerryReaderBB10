import bb.cascades 1.3

// Developer tools builds only: the "Screenshot" overflow action shared by LibraryPage and
// ReaderPage. Each page creates it unattached in attachedObjects, adds it with addAction() only
// when devToolsEnabled, and handles onTriggered itself, so a release build never shows it.
ActionItem {
    title: qsTr("Screenshot")
    imageSource: "asset:///icons/action/camera.png"
    ActionBar.placement: ActionBarPlacement.InOverflow
}

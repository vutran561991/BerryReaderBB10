import bb.cascades 1.3

// Overflow action "Library folders": the owner opens the folders page on `foldersRequested`. Split out of
// LibraryPage.qml (pure extraction, no behaviour change).
ActionItem {
    title: qsTr("Library folders")
    imageSource: "asset:///icons/action/folder.png"
    ActionBar.placement: ActionBarPlacement.InOverflow
    signal foldersRequested()
    onTriggered: {
        debugLog.act("lib sources");
        foldersRequested();
    }
}

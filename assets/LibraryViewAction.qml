import bb.cascades 1.3

// The grid / list toggle of the Library action bar (stored through libraryModel). Split out of
// LibraryPage.qml (pure extraction, no behaviour change).
ActionItem {
    title: libraryModel.gridView ? qsTr("List view") : qsTr("Grid view")
    imageSource: libraryModel.gridView ? "asset:///icons/action/list.png" : "asset:///icons/action/grid.png"
    ActionBar.placement: ActionBarPlacement.OnBar
    onTriggered: {
        debugLog.act("lib view to=" + (libraryModel.gridView ? "list" : "grid"));
        libraryModel.setGridView(!libraryModel.gridView);
    }
}

import bb.cascades 1.3

// Overflow action "Refresh library": clears a stale notice (`noticeCleared`, so the Stop/Pause rows
// are not hidden) and starts a scan. Split out of LibraryPage.qml (pure extraction).
ActionItem {
    title: qsTr("Refresh library")
    imageSource: "asset:///icons/action/refresh.png"
    enabled: !libraryQueue.scanning
    ActionBar.placement: ActionBarPlacement.InOverflow
    signal noticeCleared()
    onTriggered: {
        debugLog.act("lib refresh");
        noticeCleared();
        libraryQueue.refresh();
    }
}

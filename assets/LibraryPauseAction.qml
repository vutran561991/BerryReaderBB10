import bb.cascades 1.3

// Overflow action "Pause all" / "Resume all": both clear a stale notice (`noticeCleared`). Split out
// of LibraryPage.qml (pure extraction, no behaviour change).
ActionItem {
    title: libraryQueue.pauseAll ? qsTr("Resume all") : qsTr("Pause all")
    imageSource: libraryQueue.pauseAll ? "asset:///icons/action/play.png" : "asset:///icons/action/pause.png"
    enabled: libraryQueue.pauseAll || libraryModel.pendingCount > 0
    ActionBar.placement: ActionBarPlacement.InOverflow
    signal noticeCleared()
    onTriggered: {
        debugLog.act("lib pause all to=" + !libraryQueue.pauseAll);
        noticeCleared();
        libraryQueue.setPauseAll(!libraryQueue.pauseAll);
    }
}

import bb.cascades 1.3
// QtQuick types (Connections) are only available through an import; aliased so its names never
// clash with bb.cascades (as in LibraryPage.qml).
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// The Library status banner. Exactly
// one state shows at a time, by priority:
//   1. a notice (an error or a duplicate; `statusText`) with a Close button;
//   2. the import row while a book or folder is added and scanned: a small spinner, small text and a
//      "Stop" button (it only stops the scan or the single-file add; found books stay). It has no
//      Close button and no timer: it ends when the queue flags go false;
//   3. the paused row, with "Resume" only when the user paused (Pause all); a system pause (background,
//      battery, memory, disk) resumes by itself, so it has no button;
//   4. the preparing row "Preparing books... N%" with "k/n" and a "Pause" button, N over the whole batch.
// Bound to the owner (LibraryHeader) through the properties below and to the context objects
// libraryQueue and libraryModel; it keeps no timer and no copy of the book list.
Container {
    id: banner
    // The notice text and the duplicate book of the last import (set by the owner; empty = none).
    property string statusText: ""
    property string duplicateId: ""
    // The spinner runs only while the app is on screen and the Library page is not covered.
    property bool spinnerActive: true

    signal openExistingRequested()
    signal noticeDismissed()

    // Which state shows (priority above). A notice never shows while a command runs (busy), as the old
    // Dismiss button did not.
    property bool noticeShown: banner.statusText.length > 0 && !libraryQueue.busy
    property bool importShown: !banner.noticeShown
                               && (libraryQueue.adding || libraryQueue.scanning || libraryQueue.busy)
    property bool pausedShown: !banner.noticeShown && !banner.importShown
                               && (libraryQueue.paused
                                   || (libraryQueue.pauseAll && !libraryQueue.processing
                                       && libraryModel.pendingCount > 0))
    // `runActive` keeps the percent from being computed before updateBatch has set `batchBase`.
    property bool preparingShown: !banner.noticeShown && !banner.importShown && !banner.pausedShown
                                  && libraryQueue.processing && banner.runActive

    // The batch: the books that are not Ready when the
    // queue goes idle -> busy, plus any added while it stays busy. `batchBase` is the number of Ready
    // and Failed books when the batch started, so a Failed book counts as finished and the run ends at
    // n/n; max(0, ...) keeps `finished` valid when a retried failed book lowers failedCount.
    property bool runActive: false
    property int batchBase: 0
    property int finished: Math.max(0, libraryModel.readyCount + libraryModel.failedCount - banner.batchBase)
    property int total: banner.finished + libraryModel.pendingCount
    // The book being built adds its own percent (capped at 99) so N moves between books; it never
    // falls back to 0 when the next book starts, as the whole batch is the denominator.
    property real frac: libraryQueue.processing ? Math.min(libraryQueue.progress, 99) / 100 : 0
    property int percent: banner.total > 0 ? Math.floor(100 * (banner.finished + banner.frac) / banner.total) : 0

    // Opens or closes the batch from the counts; also runs once at creation (the app can start with
    // books already queued).
    function updateBatch() {
        if (!banner.runActive && libraryModel.pendingCount > 0) {
            banner.batchBase = libraryModel.readyCount + libraryModel.failedCount;
            banner.runActive = true;
        } else if (banner.runActive && libraryModel.pendingCount === 0) {
            banner.runActive = false;
        }
    }
    onCreationCompleted: banner.updateBatch()

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill

    attachedObjects: [
        QtQuick.Connections {
            target: libraryModel
            onCountsChanged: banner.updateBatch()
        }
    ]

    // 1. Notice: an error or a duplicate; the user closes it.
    Container {
        visible: banner.noticeShown
        layout: StackLayout {}
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            verticalAlignment: VerticalAlignment.Center
            Label {
                text: banner.statusText
                textFormat: TextFormat.Plain // the duplicate notice carries a book title (untrusted)
                multiline: true
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            }
            Button {
                text: qsTr("Close")
                verticalAlignment: VerticalAlignment.Center
                onClicked: {
                    debugLog.act("lib notice dismiss len=" + banner.statusText.length);
                    banner.noticeDismissed();
                }
            }
        }
        Button {
            text: qsTr("Open existing book")
            visible: banner.duplicateId.length > 0
            onClicked: {
                debugLog.act("lib duplicate open existing");
                banner.openExistingRequested();
            }
        }
    }

    // 2. Import row: a book or folder is added and scanned. Closes by itself (flags only).
    Container {
        visible: banner.importShown
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        verticalAlignment: VerticalAlignment.Center
        ActivityIndicator {
            running: banner.spinnerActive
            preferredWidth: ui.du(3)
            preferredHeight: ui.du(3)
            verticalAlignment: VerticalAlignment.Center
        }
        Label {
            text: libraryQueue.adding ? qsTr("Adding to the library...")
                  : (libraryQueue.scanning ? qsTr("Scanning the library...") : qsTr("Working..."))
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
        }
        // "Stop", not "Cancel": it only stops the scan or the single-file add; books
        // already found stay. Button minimum size on a one-line row is a GUESS, to be checked on a device.
        Button {
            text: qsTr("Stop")
            visible: libraryQueue.scanning || libraryQueue.adding
            verticalAlignment: VerticalAlignment.Center
            onClicked: {
                debugLog.act("lib scan cancel");
                libraryQueue.cancel();
            }
        }
    }

    // 3. Paused row: "Resume" only when the user paused; the button sits where "Pause" sits.
    Container {
        visible: banner.pausedShown
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        verticalAlignment: VerticalAlignment.Center
        Label {
            text: qsTr("Preparing books is paused.")
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
        }
        Button {
            text: qsTr("Resume")
            visible: libraryQueue.pauseAll
            verticalAlignment: VerticalAlignment.Center
            onClicked: {
                debugLog.act("lib resume all from banner");
                banner.noticeDismissed(); // clears any stale notice (owner resets text and duplicate)
                libraryQueue.setPauseAll(false);
            }
        }
    }

    // 4. Preparing row: N% over the batch at the left, "k/n" and "Pause" at the right.
    Container {
        visible: banner.preparingShown
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        verticalAlignment: VerticalAlignment.Center
        Label {
            text: qsTr("Preparing books... %1%").arg(banner.percent)
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
        }
        // Digits only; "k/n" is not translated text.
        Label {
            text: banner.finished + "/" + banner.total
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
            verticalAlignment: VerticalAlignment.Center
        }
        Button {
            text: qsTr("Pause")
            verticalAlignment: VerticalAlignment.Center
            onClicked: {
                debugLog.act("lib pause all from banner");
                banner.noticeDismissed(); // clears any stale notice (owner resets text and duplicate)
                libraryQueue.setPauseAll(true);
            }
        }
    }
}

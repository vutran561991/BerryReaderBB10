import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// "Library folders": the folders and the single books the user added,
// each with where it lives (device storage or SD card), how many books it holds and whether it is
// there now (a removed SD card shows "Not available"; nothing is deleted then). A tap does nothing;
// touching and holding a folder row opens "Remove from library", which asks before removing it: its
// books leave the library, the files in the folder are never touched. Rows are LibrarySourceItem.
// The lists come from libraryModel.requestSources() (worker thread); availability is observed at
// each load, never stored. Add folder opens the folder browser (signal `addFolderRequested`);
// Refresh scans the library now (libraryQueue.refresh).
Page {
    id: page
    objectName: "librarySourcesPage"

    // Folder waiting for the answer of the remove dialog.
    property string removeId: ""
    property bool removeDialogOpen: false
    property bool loaded: false
    property bool loadFailed: false
    property int moreFiles: 0
    property int rowCount: 0

    signal addFolderRequested()
    signal modalStateChanged(bool open)

    // Last path segment of a folder path (string work only); the whole path when it has none.
    function shortName(path) {
        var trimmed = String(path);
        while (trimmed.length > 0 && trimmed.charAt(trimmed.length - 1) === "/") {
            trimmed = trimmed.substring(0, trimmed.length - 1);
        }
        var cut = trimmed.lastIndexOf("/");
        var last = cut >= 0 ? trimmed.substring(cut + 1) : trimmed;
        return last.length > 0 ? last : String(path);
    }

    function fill(ok, folders, files, more) {
        page.loaded = true;
        page.loadFailed = !ok;
        page.moreFiles = more;
        if (!ok) {
            return;
        }
        sourceModel.clear();
        for (var i = 0; i < folders.length; ++i) {
            var f = folders[i];
            sourceModel.append({
                "kind": "folder",
                "folderId": f.folderId,
                "name": page.shortName(f.path),
                "path": f.path,
                "sub": f.volumeText + " · " + f.statusText,
                "available": f.available
            });
        }
        for (var j = 0; j < files.length; ++j) {
            var b = files[j];
            sourceModel.append({
                "kind": "file",
                "folderId": 0,
                "name": b.name,
                "path": b.path,
                "sub": b.volumeText + " · " + b.statusText,
                "available": b.available
            });
        }
        page.rowCount = folders.length + files.length;
    }

    // Asks before removing a folder; nothing is removed until the dialog is confirmed.
    function confirmRemove(folderId, path) {
        debugLog.act("sources remove ask id=" + folderId);
        page.removeId = String(folderId);
        removeDialog.body = qsTr("Remove %1 from the library? The books found only in this folder leave the library, with their covers, bookmarks and reading positions. The book files in the folder are not touched.").arg(path);
        if (!page.removeDialogOpen) {
            page.removeDialogOpen = true;
            page.modalStateChanged(true);
        }
        removeDialog.show();
    }

    titleBar: TitleBar { title: qsTr("Library folders") }

    Container {
        layout: StackLayout {}
        leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
        topPadding: ui.du(Tokens.sectionGap)
        Label {
            text: qsTr("Scanning the library...")
            visible: libraryQueue.scanning
        }
        Label {
            text: qsTr("The folders could not be read.")
            visible: page.loadFailed
            multiline: true
        }
        Label {
            text: qsTr("No folders or books added yet. Tap Add folder to choose where your books are.")
            visible: page.loaded && !page.loadFailed && page.rowCount === 0
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        Label {
            text: qsTr("Touch and hold a folder to remove it from the library. Books stay where they are.")
            visible: page.rowCount > 0
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
        Label {
            text: qsTr("%1 more single books are not listed.").arg(page.moreFiles)
            visible: page.moreFiles > 0
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        ListView {
            id: sourceList
            dataModel: sourceModel
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            property real rowPad: ui.du(1.5)
            property variant secondary: Color.create(Tokens.colorTextSecondary)
            // A tap removes nothing (the review found a single tap too destructive); removal is the
            // long-press menu of a folder row. The log line has the kind only, never a path.
            onTriggered: {
                debugLog.act("sources tap kind=" + sourceModel.data(indexPath).kind);
            }
            // Folder rows and file rows differ only in the long-press menu.
            function itemType(data, indexPath) {
                return data.kind;
            }
            // Called by the context menu of a folder row (the row cannot reach the page id).
            function confirmRemove(folderId, path) {
                page.confirmRemove(folderId, path);
            }
            listItemComponents: [
                ListItemComponent {
                    type: "folder"
                    LibrarySourceItem {
                        id: folderItem
                        contextActions: [
                            ActionSet {
                                ActionItem {
                                    title: qsTr("Remove from library")
                                    imageSource: "asset:///icons/action/close.png"
                                    onTriggered: folderItem.owner.confirmRemove(folderItem.folderId, folderItem.folderPath)
                                }
                            }
                        ]
                    }
                },
                ListItemComponent {
                    type: "file"
                    LibrarySourceItem {}
                }
            ]
        }
    }

    actions: [
        ActionItem {
            title: qsTr("Add folder")
            imageSource: "asset:///icons/action/plus.png"
            enabled: !libraryQueue.busy
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                debugLog.act("sources add folder");
                page.addFolderRequested();
            }
        },
        ActionItem {
            title: qsTr("Refresh")
            imageSource: "asset:///icons/action/refresh.png"
            enabled: !libraryQueue.scanning
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                debugLog.act("sources refresh");
                libraryQueue.refresh();
            }
        }
    ]

    attachedObjects: [
        ArrayDataModel { id: sourceModel },
        SystemDialog {
            id: removeDialog
            title: qsTr("Remove folder")
            confirmButton.label: qsTr("Remove")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (page.removeDialogOpen) {
                    page.removeDialogOpen = false;
                    page.modalStateChanged(false);
                }
                var confirmed = value === SystemUiResult.ConfirmButtonSelection;
                debugLog.act("sources remove answer confirm=" + confirmed);
                if (confirmed && page.removeId.length > 0) {
                    libraryQueue.removeFolder(parseInt(page.removeId, 10));
                }
                page.removeId = "";
            }
        },
        QtQuick.Connections {
            target: libraryModel
            onSourcesLoaded: page.fill(ok, folders, files, moreFiles)
        },
        // The queue reports changes about twice a second at most; the list is read again each time.
        QtQuick.Connections {
            target: libraryQueue
            onLibraryChanged: libraryModel.requestSources()
            onScanningChanged: libraryModel.requestSources()
        }
    ]

    onCreationCompleted: {
        debugLog.log("nav", "LibrarySourcesPage created");
        libraryModel.requestSources();
    }

    QtQuick.Component.onDestruction: {
        if (page.removeDialogOpen) {
            page.removeDialogOpen = false;
            page.modalStateChanged(false);
        }
    }
}

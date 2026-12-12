import bb.cascades 1.3
// QtQuick types (Connections) are only available through an import; aliased so its names never
// clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// In-app folder browser of "Choose folder". It only navigates folders:
// it starts at the two storage roots (device storage and the SD card), lists the sub-folders of
// the folder it is in, and "Use this folder" hands that folder to the owner (signal `chosen`),
// which adds it to the library. The listing runs on a worker thread (folderBrowser); the browser
// cannot leave shared storage or the SD card, and the add is validated again by the library
// (libraryQueue.addFolder). Files are never listed or opened here.
Page {
    id: page
    objectName: "folderBrowserPage"

    // The folder shown ("" = the roots), its parent ("" = go to the roots) and what it holds.
    property string currentPath: ""
    property string parentPath: ""
    property bool selectable: false
    property bool failed: false
    property bool truncated: false
    property bool sdPresent: true
    property int books: 0
    property int entryCount: 0

    signal chosen(string path)

    function fill(result) {
        if (!result.ok) {
            // A folder that cannot be listed changes nothing but the notice: the folder shown, its
            // parent and its list stay, so "Up" still goes to the folder the user came from.
            page.failed = true;
            return;
        }
        page.failed = false;
        page.currentPath = result.path;
        page.parentPath = result.parent;
        page.selectable = result.selectable;
        page.truncated = result.truncated;
        page.books = result.books;
        page.sdPresent = result.sdPresent === undefined ? true : result.sdPresent;
        folderModel.clear();
        page.entryCount = 0;
        for (var i = 0; i < result.entries.length; ++i) {
            var e = result.entries[i];
            var title = e.name;
            if (result.path.length === 0) {
                title = e.name === "sd" ? qsTr("SD card") : qsTr("Device storage");
            }
            folderModel.append({ "title": title, "path": e.path });
        }
        page.entryCount = result.entries.length;
    }

    function goUp() {
        debugLog.act("folders up");
        folderBrowser.open(page.parentPath);
    }

    titleBar: TitleBar { title: qsTr("Choose folder") }

    Container {
        layout: StackLayout {}
        leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
        topPadding: ui.du(Tokens.sectionGap)
        Label {
            text: page.currentPath.length > 0 ? page.currentPath : qsTr("Choose where your books are.")
            textFormat: TextFormat.Plain
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
        Label {
            text: page.books === 1 ? qsTr("1 book in this folder") : qsTr("%1 books in this folder").arg(page.books)
            visible: page.currentPath.length > 0 && page.books > 0
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Label {
            text: qsTr("No SD card found.")
            visible: page.currentPath.length === 0 && !page.sdPresent
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Label {
            text: qsTr("This folder cannot be opened.")
            visible: page.failed
            multiline: true
        }
        Label {
            text: qsTr("There are more folders than can be listed. Open a folder to go deeper.")
            visible: page.truncated
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        Label {
            text: qsTr("No subfolders. Tap Use this folder to add the books here.")
            visible: !page.failed && page.currentPath.length > 0 && page.entryCount === 0
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
        ListView {
            id: folderList
            dataModel: folderModel
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            property real rowPad: ui.du(1.5)
            onTriggered: {
                var entry = folderModel.data(indexPath);
                debugLog.act("folders open index=" + indexPath[0]);
                folderBrowser.open(entry.path);
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    CustomListItem {
                        id: folderItem
                        dividerVisible: true
                        highlightAppearance: HighlightAppearance.Frame
                        Container {
                            layout: StackLayout {}
                            topPadding: folderItem.ListItem.view.rowPad; bottomPadding: folderItem.ListItem.view.rowPad
                            Label {
                                text: folderItem.ListItem.data.title
                                textFormat: TextFormat.Plain
                                multiline: true
                                verticalAlignment: VerticalAlignment.Center
                            }
                        }
                    }
                }
            ]
        }
    }

    actions: [
        ActionItem {
            title: qsTr("Use this folder")
            imageSource: "asset:///icons/action/check.png"
            enabled: page.selectable && page.currentPath.length > 0 && !libraryQueue.busy
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                debugLog.act("folders choose");
                page.chosen(page.currentPath);
            }
        },
        ActionItem {
            title: qsTr("Up")
            imageSource: "asset:///icons/action/back.png"
            enabled: page.currentPath.length > 0
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.goUp()
        }
    ]

    attachedObjects: [
        ArrayDataModel { id: folderModel },
        QtQuick.Connections {
            target: folderBrowser
            onListed: page.fill(result)
        }
    ]

    onCreationCompleted: {
        debugLog.log("nav", "FolderBrowserPage created");
        folderBrowser.open("");
    }
}

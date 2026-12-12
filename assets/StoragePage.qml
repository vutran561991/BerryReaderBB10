import bb.cascades 1.3
// QtQuick types (Connections) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Storage: read-only sizes of what the app keeps, as numbers only,
// computed on a worker thread (storageUsage: bounded walk, no delete, no file is opened): Reading
// content (the built books), Layout cache, Covers and Fonts. There is no "Books" row any more: the
// book files stay in the user's folders, the app keeps no copy of them. The only action
// is the existing "Clear layout cache" (readerViewport.clearLayoutCache, moved here from
// Settings); it never touches the books, reading positions, bookmarks, fonts or covers. The library folders are managed on the "Library folders" page of the Library.
Page {
    id: page
    objectName: "storagePage"

    // Result of the last "Clear layout cache" (empty until the button is used).
    property string cacheStatus: ""

    titleBar: TitleBar { title: qsTr("Storage") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            topPadding: ui.du(Tokens.sectionGap); bottomPadding: ui.du(Tokens.pagePadding)

            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                visible: storageUsage.busy
                ActivityIndicator { running: storageUsage.busy; verticalAlignment: VerticalAlignment.Center }
                Label {
                    text: qsTr("Measuring...")
                    verticalAlignment: VerticalAlignment.Center
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
            }
            StorageRow { title: qsTr("Reading content"); value: storageUsage.contentText; shown: storageUsage.ready }
            StorageRow { title: qsTr("Layout cache"); value: storageUsage.layoutCacheText; shown: storageUsage.ready }
            StorageRow { title: qsTr("Covers"); value: storageUsage.coversText; shown: storageUsage.ready }
            StorageRow { title: qsTr("Fonts"); value: storageUsage.fontsText; shown: storageUsage.ready }
            Label {
                text: qsTr("The sizes are a lower bound: the app has too many files to count them all.")
                visible: storageUsage.ready && storageUsage.truncated
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }

            Button {
                text: qsTr("Clear layout cache")
                topMargin: ui.du(Tokens.sectionGap * 2)
                onClicked: {
                    page.cacheStatus = qsTr("Clearing...");
                    debugLog.log("ui", "clear layout cache");
                    readerViewport.clearLayoutCache();
                }
            }
            Label {
                text: page.cacheStatus.length > 0 ? page.cacheStatus
                    : qsTr("Frees disk space used by saved page layouts. Your books, reading positions, bookmarks, fonts and covers are not touched; pages are laid out again when needed.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }

    attachedObjects: [
        // The layout cache is cleared on the reader's worker thread; this is its answer.
        QtQuick.Connections {
            target: readerViewport
            onLayoutCacheCleared: {
                page.cacheStatus = ok ? qsTr("Layout cache cleared.")
                    : qsTr("Some cache files could not be removed.");
                storageUsage.refresh();
            }
        }
    ]

    onCreationCompleted: storageUsage.refresh()
}

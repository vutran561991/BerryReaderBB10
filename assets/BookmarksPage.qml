import bb.cascades 1.3
// QtQuick types (Connections) are only available through an import; aliased so its ListView and
// other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Bookmarks of the open book, in reading order. Each one is a character
// anchor, never a page, so it opens on the same sentence after a font or layout change. Each
// row reads "68% · Chapter 12" with the text around the place: the percent is the whole-book
// percent from core::BookProgress, the same function as the reader footer (readingSession adds
// `bookPermille`); it is left out when unknown. A tap opens the bookmark through the reading
// session and main.qml closes the page (signal `chosen`); a long press offers Remove. The Add
// action (Signature) stores a bookmark at the current place (readingSession.addBookmark(); the
// answer is the toast of the reader page beneath and the list, which is read again). The list comes from readingSession (worker thread).
Page {
    id: page
    objectName: "bookmarksPage"
    signal chosen()

    // Copies the entries and adds the text shown, so the list items read only ListItem.data.
    function fill(entries) {
        bookmarkModel.clear();
        for (var i = 0; i < entries.length; ++i) {
            var entry = entries[i];
            var chapter = entry.chapterTitle.length > 0 ? entry.chapterTitle
                          : qsTr("Chapter %1").arg(entry.chapterIndex + 1);
            bookmarkModel.append({
                "id": entry.id,
                "chapterIndex": entry.chapterIndex,
                "heading": entry.bookPermille >= 0 ? qsTr("%1% · %2").arg(Math.floor(entry.bookPermille / 10)).arg(chapter)
                                                   : chapter,
                "preview": entry.preview
            });
        }
        emptyLabel.visible = entries.length === 0;
    }

    titleBar: TitleBar { title: qsTr("Bookmarks") }

    actions: [
        ActionItem {
            title: qsTr("Add")
            imageSource: "asset:///icons/action/plus.png"
            enabled: readingSession.active
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: readingSession.addBookmark()
        }
    ]

    Container {
        layout: StackLayout {}
        Label {
            id: emptyLabel
            text: qsTr("No bookmarks yet. Use Add to keep your place.")
            visible: false
            multiline: true
            horizontalAlignment: HorizontalAlignment.Center
        }
        ListView {
            id: bookmarkList
            dataModel: bookmarkModel
            onTriggered: {
                var entry = bookmarkModel.data(indexPath);
                debugLog.log("ui", "bookmark " + entry.id + " chapter " + entry.chapterIndex);
                readingSession.goToBookmark(entry.id);
                page.chosen();
            }
            function remove(bookmarkId) {
                debugLog.log("ui", "remove bookmark " + bookmarkId);
                readingSession.removeBookmark(bookmarkId);
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        id: bookmarkItem
                        imageSource: "asset:///icons/bookmark.png"
                        // Book text is untrusted: shown literally, never as markup.
                        textFormat: TextFormat.Plain
                        title: ListItem.data.heading
                        description: ListItem.data.preview
                        contextActions: [
                            // No title: the header would show book text and ActionSet has no textFormat.
                            ActionSet {
                                DeleteActionItem {
                                    title: qsTr("Remove")
                                    onTriggered: bookmarkItem.ListItem.view.remove(bookmarkItem.ListItem.data.id)
                                }
                            }
                        ]
                    }
                }
            ]
        }
    }

    attachedObjects: [
        ArrayDataModel { id: bookmarkModel },
        QtQuick.Connections {
            target: readingSession
            onBookmarksLoaded: page.fill(entries)
        }
    ]

    onCreationCompleted: {
        debugLog.log("nav", "BookmarksPage created");
        readingSession.requestBookmarks();
    }
}

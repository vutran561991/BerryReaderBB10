import bb.cascades 1.3
// QtQuick types (Connections) are only available through an import; aliased so its ListView and
// other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Search in book. The query goes to the `bookSearch` context
// object (its own thread, whole book, case and diacritic insensitive, at least 2 characters, at
// most 100 results); results arrive in batches and are listed with the chapter, the whole-book
// percent and the text around the match (snippetHtml: the platform escapes the book text and adds
// only <b>, so it is shown as HTML). A tap opens the place through readingSession and main.qml
// closes the page (signal `chosen`). A new query, a result tap and closing the page cancel the
// running search. The text field reports its focus (`fieldFocusChanged`) like the Library page,
// and gives it up before a result opens, or Space would not turn pages afterwards.
Page {
    id: page
    objectName: "searchPage"
    signal chosen()
    signal fieldFocusChanged(bool focused)

    // Text under the field: why nothing is listed, or how many results there are.
    property string status: ""

    // Untranslated codes of bookSearch.failed become text here.
    function failText(reason) {
        if (reason === "noBook") {
            return qsTr("Open a book to search in it.");
        }
        if (reason === "tooShort") {
            return qsTr("Type at least 2 characters.");
        }
        if (reason === "tooLong") {
            return qsTr("The search text is too long.");
        }
        if (reason === "invalid") {
            return qsTr("This search text cannot be used.");
        }
        return qsTr("The book could not be searched.");
    }

    function runSearch() {
        resultModel.clear();
        page.status = "";
        debugLog.log("ui", "search start length " + searchField.text.length);
        debugLog.act("search submit len=" + searchField.text.length);
        bookSearch.start(searchField.text);
    }

    function addResults(results) {
        for (var i = 0; i < results.length; ++i) {
            var r = results[i];
            resultModel.append({
                "heading": r.chapterTitle.length > 0 ? r.chapterTitle : qsTr("Chapter %1").arg(r.spineIndex + 1),
                "percent": r.bookPermille >= 0 ? Math.floor(r.bookPermille / 10) + "%" : "",
                "snippet": r.snippetHtml,
                "spineIndex": r.spineIndex,
                "blockId": r.blockId,
                "codepointOffset": r.codepointOffset
            });
        }
    }

    function finishedText(count, truncated) {
        if (count === 0) {
            return qsTr("No results.");
        }
        if (truncated) {
            return qsTr("The first %1 results are shown. Narrow the search to see others.").arg(count);
        }
        return qsTr("%1 results").arg(count);
    }

    function openResult(entry) {
        debugLog.log("ui", "search result chapter " + entry.spineIndex);
        debugLog.act("search result open chapter=" + entry.spineIndex + " listed=" + resultModel.size());
        // Focus first (see the header), then stop the search and move.
        searchField.loseFocus();
        bookSearch.cancel();
        readingSession.goToBbifLocation(entry.spineIndex, entry.blockId, entry.codepointOffset);
        page.chosen();
    }

    titleBar: TitleBar { title: qsTr("Search in book") }

    Container {
        layout: StackLayout {}
        leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
        topPadding: ui.du(Tokens.sectionGap)

        TextField {
            id: searchField
            hintText: qsTr("Search in book (2 characters or more)")
            clearButtonVisible: true
            input.submitKey: SubmitKey.Search
            input.onSubmitted: page.runSearch()
            onFocusedChanged: page.fieldFocusChanged(focused)
        }
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            topMargin: ui.du(1)
            visible: bookSearch.running || page.status.length > 0
            ActivityIndicator {
                running: bookSearch.running
                visible: bookSearch.running
                verticalAlignment: VerticalAlignment.Center
            }
            Label {
                text: page.status
                multiline: true
                verticalAlignment: VerticalAlignment.Center
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
        ListView {
            id: resultList
            dataModel: resultModel
            onTriggered: page.openResult(resultModel.data(indexPath))
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    CustomListItem {
                        id: item
                        property string heading: ListItem.data.heading
                        property string percent: ListItem.data.percent
                        property string snippet: ListItem.data.snippet
                        Container {
                            layout: StackLayout {}
                            topPadding: ui.du(1); bottomPadding: ui.du(1)
                            Container {
                                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                                Label {
                                    text: item.heading
                                    textFormat: TextFormat.Plain
                                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                                    textStyle.base: SystemDefaults.TextStyles.PrimaryText
                                }
                                Label {
                                    text: item.percent
                                    textStyle.base: SystemDefaults.TextStyles.SmallText
                                }
                            }
                            Label {
                                text: item.snippet
                                textFormat: TextFormat.Html
                                multiline: true
                                textStyle.base: SystemDefaults.TextStyles.SmallText
                            }
                        }
                    }
                }
            ]
        }
    }

    attachedObjects: [
        ArrayDataModel { id: resultModel },
        // A closed book leaves no stale results, status or running search behind.
        QtQuick.Connections {
            target: readingSession
            onActiveChanged: {
                if (!readingSession.active) {
                    bookSearch.cancel();
                    resultModel.clear();
                    page.status = "";
                }
            }
        },
        QtQuick.Connections {
            target: bookSearch
            onResultsAdded: page.addResults(results)
            onFinished: {
                debugLog.log("ui", "search finished count " + count + " cancelled " + cancelled);
                if (!cancelled) {
                    page.status = page.finishedText(count, truncated);
                }
            }
            onFailed: {
                debugLog.act("search failed reason=" + reason);
                page.status = page.failText(reason);
            }
        }
    ]

    // Called by ReaderRoutes.openSearch after the push: a requestFocus() in onCreationCompleted
    // runs before the page has a parent and Cascades warns "unexpected parent QObject(0x0)".
    function focusField() {
        searchField.requestFocus();
    }

    onCreationCompleted: {
        debugLog.act("search open");
    }

    // A page that is closed must not leave a search running; focus is released for the reader.
    QtQuick.Component.onDestruction: {
        bookSearch.cancel();
        page.fieldFocusChanged(false);
    }
}

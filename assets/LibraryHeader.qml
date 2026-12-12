import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Header of the Library page: the status banner (LibraryStatusBanner:
// notice, import row, paused and preparing rows), the library states, the contextual search
// field (Show and Sort live in the TabbedPane sidebar of main.qml; the old "N books"
// summary line and the "N of M ready / K failed" line are gone). Grid / list is the view
// toggle on the action bar. A notice (error or duplicate) stays until the user closes it or the next import, rebuild
// or delete replaces it; no timer ever clears it.
// Everything here is bound to the owner (LibraryPage) or to the
// context objects libraryQueue and libraryModel; the owner calls loseFocus() before the reader opens,
// or reader capture (Space paging) stays off.
Container {
    id: header
    // Status banner text and the duplicate book of the last import (owned by LibraryPage).
    property string statusText: ""
    property string duplicateId: ""
    // The search field is shown while true or while a search text exists.
    property bool searchOpen: false
    // The banner spinner runs only while the app is on screen and the page is not covered (LibraryPage).
    property bool spinnerActive: true

    signal openExistingRequested()
    signal noticeDismissed()
    signal fieldFocusChanged(bool focused)

    function focusSearch() {
        searchField.requestFocus();
    }
    function loseFocus() {
        searchField.loseFocus();
    }
    // Empties the search (the list shows every book again) and drops the focus.
    function clearSearch() {
        if (searchField.text.length > 0) {
            debugLog.act("lib search clear");
            searchField.text = "";
            libraryModel.setSearch("");
        }
        searchField.loseFocus();
    }

    layout: StackLayout {}
    leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
    topPadding: ui.du(Tokens.sectionGap); bottomPadding: ui.du(1)

    // The status banner (LibraryStatusBanner): one state at a time (notice, import row, paused
    // row, preparing row); the owner's notice and duplicate book pass straight through.
    LibraryStatusBanner {
        statusText: header.statusText
        duplicateId: header.duplicateId
        spinnerActive: header.spinnerActive
        onOpenExistingRequested: header.openExistingRequested()
        onNoticeDismissed: header.noticeDismissed()
    }
    // Library states: the database could not be read, or it holds no book yet.
    Label {
        text: qsTr("The library could not be read. Close and open the app again.")
        visible: libraryModel.loadFailed
        multiline: true
        textStyle.base: SystemDefaults.TextStyles.SubtitleText
    }
    Label {
        text: qsTr("Your library is empty. Tap Add to choose a folder of books or a single EPUB, TXT or MOBI file.")
        visible: libraryModel.loaded && !libraryModel.loadFailed && libraryModel.count === 0 && !libraryModel.searching && libraryModel.filter === "all"
        multiline: true
        textStyle.base: SystemDefaults.TextStyles.SubtitleText
    }
    Label {
        text: libraryModel.searching ? qsTr("No book matches your search.") : qsTr("No book matches this filter.")
        visible: (libraryModel.searching || libraryModel.filter !== "all") && libraryModel.count === 0 && !libraryModel.loadFailed
        multiline: true
    }
    TextField {
        id: searchField
        hintText: qsTr("Search title or author")
        clearButtonVisible: true
        visible: header.searchOpen || libraryModel.searching
        // Length only: the text is private.
        onTextChanging: {
            debugLog.act("lib search len=" + text.length);
            libraryModel.setSearch(text);
        }
        onFocusedChanged: header.fieldFocusChanged(focused)
    }
}

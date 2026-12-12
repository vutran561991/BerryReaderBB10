import bb.cascades 1.3

// Long-press actions of one book in the Library (grid cell and list row share them): Details,
// Edit, Rebuild (READY books only), Retry (FAILED books only) and Delete. Split out of LibraryPage.qml. The item that owns it
// passes the book and the ListView (`owner`, which has showDetails/editBook/rebuildBook/
// retryBook/confirmDelete); this ActionSet is not a visual, so it cannot read ListItem itself.
ActionSet {
    id: actions
    // The ListView that owns the item (LibraryPage.libraryList).
    property variant owner
    property string bookId: ""
    property string bookTitle: ""
    // Display state of the book: "ready", "queued", "processing", "paused", "failed" or "unavailable".
    property string bookState: "ready"
    // Icons are white: the context menu is black on the device.
    // No title: the header would show the book title and ActionSet has no textFormat (untrusted text).
    // bookTitle is still passed on to the delete confirmation.
    ActionItem {
        title: qsTr("Details")
        imageSource: "asset:///icons/action/info.png"
        onTriggered: actions.owner.showDetails(actions.bookId)
    }
    ActionItem {
        title: qsTr("Edit details")
        imageSource: "asset:///icons/action/edit.png"
        onTriggered: actions.owner.editBook(actions.bookId)
    }
    // Only a READY book can be rebuilt; the others are already waiting for a build or cannot be built.
    ActionItem {
        title: qsTr("Rebuild content")
        imageSource: "asset:///icons/action/refresh.png"
        enabled: actions.bookState === "ready"
        onTriggered: actions.owner.rebuildBook(actions.bookId)
    }
    ActionItem {
        title: qsTr("Retry")
        imageSource: "asset:///icons/action/refresh.png"
        enabled: actions.bookState === "failed"
        onTriggered: actions.owner.retryBook(actions.bookId)
    }
    DeleteActionItem {
        title: qsTr("Delete")
        onTriggered: actions.owner.confirmDelete(actions.bookId, actions.bookTitle, actions.bookState === "unavailable")
    }
}

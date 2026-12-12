import bb.cascades 1.3
import bb.system 1.2

// The delete confirmation of the Library, split out of LibraryPage.qml.
// ask() shows it; nothing is removed until the user confirms, and then `confirmed` carries the book
// and the flow. `modalChanged` tells the owner when the dialog opens and closes (the page holds the
// modal guard of the shell while it is open).
SystemDialog {
    id: dialog

    // Book waiting for the answer.
    property string bookId: ""
    // True for a book whose file is gone (Yes removes what the app keeps, nothing else).
    property bool missing: false
    // True while the dialog is shown.
    property bool open: false

    signal confirmed(string bookId, bool missing)
    signal modalChanged(bool open)

    // Opens the dialog for `id`. `isMissing` selects the text for a missing file; otherwise the book
    // file in the user's folder is deleted too.
    function ask(id, title, isMissing) {
        dialog.bookId = id;
        dialog.missing = isMissing;
        dialog.title = isMissing ? qsTr("Book not available") : qsTr("Delete book");
        dialog.body = isMissing
            ? qsTr("The file of %1 is not available (the SD card may be out). Delete the book from BerryReader? Its cover, bookmarks and reading position are removed. Choose Cancel to keep everything; the book is usable again when the file returns.").arg(title)
            : qsTr("Delete %1? The book file in your folder is deleted too, together with its cover, bookmarks and reading position. This cannot be undone.").arg(title);
        if (!dialog.open) {
            dialog.open = true;
            dialog.modalChanged(true);
        }
        dialog.show();
    }

    // Releases the modal guard (also when the owner is destroyed while the dialog is shown).
    function release() {
        if (dialog.open) {
            dialog.open = false;
            dialog.modalChanged(false);
        }
    }

    title: qsTr("Delete book")
    confirmButton.label: qsTr("Delete")
    cancelButton.label: qsTr("Cancel")
    onFinished: {
        dialog.release();
        var yes = value === SystemUiResult.ConfirmButtonSelection;
        debugLog.act("lib delete answer confirm=" + yes + " missing=" + dialog.missing);
        var id = dialog.bookId;
        var wasMissing = dialog.missing;
        dialog.bookId = "";
        dialog.missing = false;
        if (yes && id.length > 0) {
            dialog.confirmed(id, wasMissing);
        }
    }
}

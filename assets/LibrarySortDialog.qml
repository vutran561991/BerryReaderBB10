import bb.cascades 1.3
import bb.system 1.2

// The sort choice of the Library (opened by the Sort tab of the sidebar), a native list dialog.
// ask(current) shows the three sorts with the current one selected; OK applies the choice through
// libraryModel.setSort, Cancel changes nothing. `answered` tells the owner the dialog is gone (it
// moves the sidebar highlight back to the filter tab); `modalChanged` tells it when the dialog
// opens and closes (the shell holds its modal guard while it is open, same wiring as
// LibraryDeleteDialog).
SystemListDialog {
    id: dialog

    // Core sort names, in the order of the list items (no headers or separators are appended, so
    // an index of selectedIndices is an index of this list).
    property variant sortNames: ["recent", "title", "added"]
    // True while the dialog is shown.
    property bool open: false

    signal answered()
    signal modalChanged(bool open)

    // Text of a core sort name ("recent", "title", "added"); used for the Sort tab title too.
    function labelFor(name) {
        if (name === "title") {
            return qsTr("Title");
        }
        if (name === "added") {
            return qsTr("Date added");
        }
        return qsTr("Recently read");
    }

    // Opens the dialog with `current` selected.
    function ask(current) {
        dialog.clearList();
        for (var i = 0; i < dialog.sortNames.length; ++i) {
            dialog.appendItem(dialog.labelFor(dialog.sortNames[i]), true, dialog.sortNames[i] === current);
        }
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

    title: qsTr("Sort by")
    selectionMode: ListSelectionMode.Single
    confirmButton.label: qsTr("OK")
    cancelButton.label: qsTr("Cancel")
    onFinished: {
        dialog.release();
        var yes = value === SystemUiResult.ConfirmButtonSelection;
        if (yes && dialog.selectedIndices.length > 0) {
            var index = dialog.selectedIndices[0];
            if (index >= 0 && index < dialog.sortNames.length) {
                var name = dialog.sortNames[index];
                if (name !== libraryModel.sort) {
                    debugLog.act("lib sort to=" + name);
                    libraryModel.setSort(name);
                }
            }
        }
        dialog.answered();
    }
}

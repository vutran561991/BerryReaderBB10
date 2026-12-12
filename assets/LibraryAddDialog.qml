import bb.cascades 1.3
import bb.system 1.2

// The "Add" chooser of the Library, split out of LibraryPage.qml: a whole folder
// or a single book, both used in place. ask() shows it; `modalChanged` tells the owner when the
// dialog opens and closes (the page holds the modal guard of the shell meanwhile).
SystemDialog {
    id: dialog

    // True while the dialog is shown.
    property bool open: false

    signal chooseFolder()
    signal chooseBook()
    signal modalChanged(bool open)

    function ask() {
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

    title: qsTr("Add books")
    body: qsTr("Choose a folder to add all the books in it (and one level of subfolders), or choose a single book. Books stay where they are; nothing is copied.")
    confirmButton.label: qsTr("Choose folder")
    customButton.label: qsTr("Choose book")
    cancelButton.label: qsTr("Cancel")
    onFinished: {
        dialog.release();
        debugLog.act("lib add answer=" + value);
        if (value === SystemUiResult.ConfirmButtonSelection) {
            dialog.chooseFolder();
        } else if (value === SystemUiResult.CustomButtonSelection) {
            dialog.chooseBook();
        }
    }
}

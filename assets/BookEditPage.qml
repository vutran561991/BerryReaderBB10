import bb.cascades 1.3
import bb.cascades.pickers 1.0
import bb.system 1.2
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Edit page of one library book: title, author, ISBN, language and the cover. A field
// changed here is locked, so "Rebuild content" keeps it; a cover chosen here is kept the same
// way. "Reset" goes back to what the book file itself says (it rebuilds the book).
// "Find on Open Library" (opt-in) opens the lookup page; main.qml handles lookupRequested.
// All reading, validation and file work is done by the C++ object `bookEditor` on its own thread;
// this page only shows its state. main.qml opens the page (openEdit) and handles resetRequested.
Page {
    id: page
    objectName: "bookEditPage"
    // The book on screen.
    property string bookId: ""
    // The fields are filled once per page, when the details arrive.
    property bool filled: false
    property bool coverPickerOpen: false
    property bool resetDialogOpen: false
    // The user chose "Reset"; main.qml leaves the page and starts the rebuild.
    signal resetRequested(string bookId)
    // The user chose "Find on Open Library"; main.qml opens the lookup page.
    signal lookupRequested(string bookId)
    signal modalStateChanged(bool open)
    signal fieldFocusChanged(bool focused)

    function updateFieldFocus() {
        page.fieldFocusChanged(titleField.focused || authorField.focused
                               || isbnField.focused || languageField.focused);
    }

    titleBar: TitleBar { title: qsTr("Edit book") }

    // Starts loading the details of a library book; the fields fill in when they arrive.
    function showBook(id) {
        page.bookId = id;
        page.filled = false;
        bookEditor.load(id);
    }
    // Copies the stored (cleaned) values into the fields.
    function fillFields() {
        titleField.text = bookEditor.title;
        authorField.text = bookEditor.author;
        isbnField.text = bookEditor.isbn;
        languageField.text = bookEditor.language;
        page.filled = true;
    }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding); topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            Label {
                text: bookEditor.message
                visible: bookEditor.message.length > 0
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
            }
            Label {
                text: qsTr("Loading...")
                visible: !bookEditor.loaded && bookEditor.message.length === 0
            }

            Container {
                layout: StackLayout {}
                visible: bookEditor.loaded

                Label { text: qsTr("Title") }
                TextField {
                    id: titleField
                    hintText: qsTr("Title")
                    onFocusedChanged: page.updateFieldFocus()
                }
                Label { text: qsTr("Author") }
                TextField {
                    id: authorField
                    hintText: qsTr("Author")
                    onFocusedChanged: page.updateFieldFocus()
                }
                Label { text: qsTr("ISBN") }
                TextField {
                    id: isbnField
                    hintText: qsTr("10 or 13 digits, or empty")
                    onFocusedChanged: page.updateFieldFocus()
                }
                Label { text: qsTr("Language") }
                TextField {
                    id: languageField
                    hintText: qsTr("Language code, for example en or vi")
                    onFocusedChanged: page.updateFieldFocus()
                }
                // The native name of the typed code; the stored value stays the code.
                Label {
                    text: languageManager.languageName(languageField.text)
                    textFormat: TextFormat.Plain
                    visible: text.length > 0
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create(Tokens.colorTextSecondary)
                }

                Button {
                    text: qsTr("Find on Open Library")
                    enabled: metadataLookup.enabled && !bookEditor.busy && !libraryQueue.busy
                    onClicked: page.lookupRequested(page.bookId)
                }
                Label {
                    text: metadataLookup.enabled
                          ? qsTr("Shows matching books and the changes they would make. Nothing is saved until you confirm.")
                          : qsTr("Open Library lookups are off. Turn them on in Settings to use this.")
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }

                Label {
                    text: qsTr("Cover")
                    topMargin: ui.du(Tokens.sectionBreak)
                    textStyle.base: SystemDefaults.TextStyles.TitleText
                }
                Container {
                    layout: DockLayout {}
                    preferredWidth: ui.du(Tokens.editCoverWidth)
                    preferredHeight: ui.du(Tokens.editCoverWidth * Tokens.coverAspect)
                    ImageView {
                        imageSource: bookEditor.coverUrl
                        preferredWidth: ui.du(Tokens.editCoverWidth)
                        preferredHeight: ui.du(Tokens.editCoverWidth * Tokens.coverAspect)
                        scalingMethod: ScalingMethod.AspectFit
                    }
                    Label {
                        text: qsTr("No cover")
                        visible: bookEditor.coverUrl.length === 0
                        horizontalAlignment: HorizontalAlignment.Center
                        verticalAlignment: VerticalAlignment.Center
                    }
                }
                Button {
                    text: qsTr("Choose cover image")
                    enabled: !bookEditor.busy && !libraryQueue.busy
                    onClicked: coverPicker.open()
                }

                Label {
                    text: bookEditor.editedSummary
                    visible: bookEditor.editedSummary.length > 0
                    multiline: true
                    topMargin: ui.du(Tokens.sectionBreak)
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
                Button {
                    text: qsTr("Reset to the book's own details")
                    enabled: bookEditor.hasEdits && !bookEditor.busy && !libraryQueue.busy
                    onClicked: {
                        if (!page.resetDialogOpen) {
                            page.resetDialogOpen = true;
                            page.modalStateChanged(true);
                        }
                        resetDialog.show();
                    }
                }
                Label {
                    text: qsTr("Reset reads the book file again: the title, author, ISBN, language and cover come from the book, and the book is rebuilt. Your reading position is kept.")
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
            }
        }
    }

    // Save is the Signature action (E2); the same call and the same enabled rule as the former
    // inline button.
    actions: [
        ActionItem {
            title: qsTr("Save")
            imageSource: "asset:///icons/action/check.png"
            enabled: bookEditor.loaded && !bookEditor.busy && !libraryQueue.busy
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: bookEditor.save(titleField.text, authorField.text, isbnField.text, languageField.text)
        }
    ]

    attachedObjects: [
        // A picture from any folder, Documents or the SD card included.
        FilePicker {
            id: coverPicker
            type: FileType.Picture
            title: qsTr("Choose a cover image")
            filter: ["*.jpg", "*.jpeg", "*.png", "*.gif"]
            onPickerOpened: {
                if (!page.coverPickerOpen) {
                    page.coverPickerOpen = true;
                    page.modalStateChanged(true);
                }
            }
            onPickerClosed: {
                if (page.coverPickerOpen) {
                    page.coverPickerOpen = false;
                    page.modalStateChanged(false);
                }
            }
            onFileSelected: bookEditor.chooseCover(selectedFiles[0])
        },
        SystemDialog {
            id: resetDialog
            title: qsTr("Reset book")
            body: qsTr("Replace your changes with the details and cover from the book file? The book is rebuilt. Your reading position is kept.")
            confirmButton.label: qsTr("Reset")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (page.resetDialogOpen) {
                    page.resetDialogOpen = false;
                    page.modalStateChanged(false);
                }
                if (value === SystemUiResult.ConfirmButtonSelection) {
                    page.resetRequested(page.bookId);
                }
            }
        },
        QtQuick.Connections {
            target: bookEditor
            // The details arrived (loaded became true): fill the fields once.
            onStateChanged: {
                if (bookEditor.loaded && !page.filled) {
                    page.fillFields();
                }
            }
            // After a save the fields show the cleaned values that were stored.
            onDetailsSaved: page.fillFields()
        },
        // Details chosen on the Open Library page were stored: read them again.
        QtQuick.Connections {
            target: metadataLookup
            onBookUpdated: {
                if (bookId === page.bookId) {
                    page.showBook(page.bookId);
                }
            }
        }
    ]

    QtQuick.Component.onDestruction: {
        if (page.coverPickerOpen) {
            page.coverPickerOpen = false;
            page.modalStateChanged(false);
        }
        if (page.resetDialogOpen) {
            page.resetDialogOpen = false;
            page.modalStateChanged(false);
        }
        page.fieldFocusChanged(false);
    }
}

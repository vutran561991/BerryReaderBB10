import bb.cascades 1.3
// QtQuick types (Connections) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// "The book file is not available", shown by ReaderPage when the reading
// session reports that neither the built content nor the book file exists. A book is normally
// used in place (device storage or the SD card), so the text says "Check the SD card or the
// folder"; only a legacy copy (library/<id>/original/, result.legacy) says that BerryReader keeps
// its own copy. The page shows the file NAME (never a path) with the location when it is known.
//
// The read-only check (libraryModel.checkAvailability, on the library worker) runs when the page
// opens, so the legacy wording and the location line show at once; "Check again" repeats it and
// never starts a rebuild. After a check: still missing (nothing else is offered); the files are
// back (offers "Open book", which opens through the normal path); only the book file is left
// (offers the existing "Rebuild content" flow, which needs that file). The owner binds `active`
// and `bookId`; both actions go up as signals.
Container {
    id: view
    property bool active: false
    property string bookId: ""
    // The user pressed "Check again" (the wording then says "still missing").
    property bool checked: false
    property bool checking: false
    // Answer of libraryModel.availabilityChecked (keys: see LibraryModel::availabilityChecked).
    property variant result: ({})

    signal openAgainRequested(string bookId)
    signal rebuildRequested(string bookId)

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    verticalAlignment: VerticalAlignment.Center
    visible: view.active
    leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)

    // Runs the read-only check when the page appears; `result` is empty until its answer.
    onActiveChanged: {
        view.checked = false;
        view.checking = false;
        view.result = ({});
        if (view.active && view.bookId.length > 0) {
            libraryModel.checkAvailability(view.bookId);
        }
    }

    // True once the answer of the check for this book has arrived.
    function answered() { return view.result.known !== undefined; }

    // The sentence under the title, from the last check.
    function statusLine() {
        if (view.checking || !view.answered()) {
            return qsTr("Checking...");
        }
        if (!view.result.known) {
            return qsTr("The book could not be checked. Try again.");
        }
        if (view.result.contentPresent) {
            return qsTr("The book's files are available again.");
        }
        if (view.result.originalPresent) {
            return qsTr("The book file is available. The reading content can be rebuilt from it.");
        }
        if (view.result.legacy) {
            return qsTr("BerryReader keeps its own copy of this book, and the copy is missing from the app storage. Delete the book from the library and add the file again.");
        }
        if (!view.checked) {
            return qsTr("The book file is not available. Check the SD card or the folder, then tap Check again.");
        }
        return qsTr("The book file is still missing. Check the SD card or the folder, or delete the book from the library.");
    }

    Label {
        text: qsTr("The book file is not available")
        multiline: true
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.TitleText
        textStyle.textAlign: TextAlign.Center
    }
    Label {
        text: view.statusLine()
        multiline: true
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.BodyText
        textStyle.textAlign: TextAlign.Center
        textStyle.color: Color.create(Tokens.colorTextSecondary)
    }
    Button {
        text: qsTr("Check again")
        focusPolicy: FocusPolicy.None
        enabled: !view.checking
        horizontalAlignment: HorizontalAlignment.Center
        onClicked: {
            view.checking = true;
            libraryModel.checkAvailability(view.bookId);
            view.checked = true;
        }
    }
    Button {
        text: qsTr("Open book")
        focusPolicy: FocusPolicy.None
        visible: view.answered() && !view.checking && view.result.known && view.result.contentPresent
        horizontalAlignment: HorizontalAlignment.Center
        onClicked: view.openAgainRequested(view.bookId)
    }
    Button {
        text: qsTr("Rebuild content")
        focusPolicy: FocusPolicy.None
        visible: view.answered() && !view.checking && view.result.known && view.result.originalPresent && !view.result.contentPresent
        horizontalAlignment: HorizontalAlignment.Center
        onClicked: view.rebuildRequested(view.bookId)
    }
    Container {
        layout: StackLayout {}
        topMargin: ui.du(Tokens.sectionGap * 2)
        visible: view.result.originalName !== undefined && view.result.originalName.length > 0
        Divider {}
        Label {
            text: qsTr("File location")
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
        }
        Label {
            // The location only when known (a missing in-place file has none: the name alone).
            text: !view.result.originalName ? "" : (view.result.locationText ? qsTr("%1 / %2").arg(view.result.locationText).arg(view.result.originalName) : view.result.originalName)
            textFormat: TextFormat.Plain
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
    }

    attachedObjects: [
        QtQuick.Connections {
            target: libraryModel
            onAvailabilityChecked: {
                if (result.bookId === view.bookId && view.active) {
                    view.result = result;
                    view.checking = false;
                }
            }
        }
    ]
}

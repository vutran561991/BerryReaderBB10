import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Open Library lookup of one book (opt-in). Shows the candidates, then a per-field preview
// (now vs proposed) where the user ticks what to keep. Nothing is stored until "Save the ticked
// changes" is confirmed. Fields the user edited by hand are marked as locked and are never
// ticked in advance. All network, parsing and storage work is done by the C++ object
// `metadataLookup` on its own thread; this page only shows its state. main.qml opens it
// (openLookup) and closes it when `done` is emitted.
Page {
    id: page
    objectName: "lookupPage"
    // The book being looked up.
    property string bookId: ""
    // True while the per-field preview is shown instead of the candidate list.
    property bool previewing: false
    property bool applyDialogOpen: false
    property bool noneDialogOpen: false
    // The user saved the chosen changes: main.qml closes the page.
    signal done()
    signal modalStateChanged(bool open)

    titleBar: TitleBar { title: qsTr("Find on Open Library") }

    // Starts the lookup; candidates arrive through metadataLookup.candidatesChanged.
    function start(id) {
        page.bookId = id;
        page.previewing = false;
        metadataLookup.lookup(id);
    }
    function fillCandidates() {
        candidateModel.clear();
        var list = metadataLookup.candidates;
        for (var i = 0; i < list.length; ++i) {
            candidateModel.append(list[i]);
        }
    }
    // One preview row: the current and proposed value, the lock, and the tick box.
    function fillRow(row, nowLabel, newLabel, lockLabel, box) {
        nowLabel.text = qsTr("Now: %1").arg(row.current.length > 0 ? row.current : qsTr("(empty)"));
        newLabel.text = row.available ? qsTr("Open Library: %1").arg(row.proposed) : qsTr("Open Library: (no value)");
        lockLabel.visible = row.locked;
        box.enabled = row.available && row.differs;
        box.checked = row.suggested;
        box.text = !row.available ? qsTr("Nothing to change")
                 : (!row.differs ? qsTr("Already the same") : qsTr("Use this value"));
    }
    function fillPreview() {
        var rows = metadataLookup.proposals;
        if (rows.length !== 4) {
            return;
        }
        page.fillRow(rows[0], titleNow, titleNew, titleLock, titleBox);
        page.fillRow(rows[1], authorNow, authorNew, authorLock, authorBox);
        page.fillRow(rows[2], isbnNow, isbnNew, isbnLock, isbnBox);
        page.fillRow(rows[3], languageNow, languageNew, languageLock, languageBox);
        // A cover is ticked in advance only when the book has none.
        coverBox.checked = metadataLookup.coverPreviewUrl.length > 0 && bookEditor.coverUrl.length === 0;
    }
    function tickedCount() {
        var n = 0;
        if (titleBox.checked && titleBox.enabled) { n++; }
        if (authorBox.checked && authorBox.enabled) { n++; }
        if (isbnBox.checked && isbnBox.enabled) { n++; }
        if (languageBox.checked && languageBox.enabled) { n++; }
        if (coverBox.checked && metadataLookup.coverPreviewUrl.length > 0) { n++; }
        return n;
    }

    Container {
        layout: StackLayout {}
        leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding); topPadding: ui.du(Tokens.pagePadding)

        Label {
            text: metadataLookup.message
            visible: metadataLookup.message.length > 0
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SubtitleText
        }
        ActivityIndicator {
            running: metadataLookup.busy
            visible: metadataLookup.busy
            horizontalAlignment: HorizontalAlignment.Center
        }
        Label {
            text: qsTr("Only the title, author and ISBN of this book are sent to openlibrary.org.")
            visible: !page.previewing
            multiline: true
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }

        // The candidates, best first.
        ListView {
            id: candidateList
            visible: !page.previewing
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            dataModel: candidateModel
            onTriggered: {
                if (metadataLookup.busy) {
                    return;
                }
                page.previewing = true;
                metadataLookup.choose(indexPath[0]);
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        imageSpaceReserved: false
                        // Open Library text is remote and untrusted: shown literally, never as markup.
                        textFormat: TextFormat.Plain
                        title: ListItem.data.title
                        description: ListItem.data.author.length > 0 ? ListItem.data.author : qsTr("(no author)")
                        status: ListItem.data.fromIsbn ? qsTr("ISBN match") : ListItem.data.year
                    }
                }
            ]
        }

        // The per-field preview of the chosen candidate.
        ScrollView {
            visible: page.previewing
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            Container {
                layout: StackLayout {}
                visible: metadataLookup.previewReady
                bottomPadding: ui.du(Tokens.pagePadding)

                Label { text: qsTr("Title"); textStyle.base: SystemDefaults.TextStyles.TitleText }
                Label { id: titleLock; text: qsTr("Locked: you edited this field. It changes only if you tick it."); multiline: true; textStyle.base: SystemDefaults.TextStyles.SmallText }
                Label { id: titleNow; multiline: true }
                Label { id: titleNew; multiline: true }
                CheckBox { id: titleBox }

                Label { text: qsTr("Author"); topMargin: ui.du(Tokens.sectionGap); textStyle.base: SystemDefaults.TextStyles.TitleText }
                Label { id: authorLock; text: qsTr("Locked: you edited this field. It changes only if you tick it."); multiline: true; textStyle.base: SystemDefaults.TextStyles.SmallText }
                Label { id: authorNow; multiline: true }
                Label { id: authorNew; multiline: true }
                CheckBox { id: authorBox }

                Label { text: qsTr("ISBN"); topMargin: ui.du(Tokens.sectionGap); textStyle.base: SystemDefaults.TextStyles.TitleText }
                Label { id: isbnLock; text: qsTr("Locked: you edited this field. It changes only if you tick it."); multiline: true; textStyle.base: SystemDefaults.TextStyles.SmallText }
                Label { id: isbnNow; multiline: true }
                Label { id: isbnNew; multiline: true }
                CheckBox { id: isbnBox }

                Label { text: qsTr("Language"); topMargin: ui.du(Tokens.sectionGap); textStyle.base: SystemDefaults.TextStyles.TitleText }
                Label { id: languageLock; text: qsTr("Locked: you edited this field. It changes only if you tick it."); multiline: true; textStyle.base: SystemDefaults.TextStyles.SmallText }
                Label { id: languageNow; multiline: true }
                Label { id: languageNew; multiline: true }
                CheckBox { id: languageBox }

                Label { text: qsTr("Cover"); topMargin: ui.du(Tokens.sectionGap); textStyle.base: SystemDefaults.TextStyles.TitleText }
                Container {
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    Container {
                        layout: StackLayout {}
                        Label { text: qsTr("Now"); textStyle.base: SystemDefaults.TextStyles.SmallText }
                        ImageView {
                            imageSource: bookEditor.coverUrl
                            preferredWidth: ui.du(Tokens.compareCoverWidth)
                            preferredHeight: ui.du(Tokens.compareCoverWidth * Tokens.coverAspect)
                            scalingMethod: ScalingMethod.AspectFit
                        }
                    }
                    Container {
                        layout: StackLayout {}
                        leftMargin: ui.du(Tokens.sectionGap)
                        Label { text: qsTr("Open Library"); textStyle.base: SystemDefaults.TextStyles.SmallText }
                        ImageView {
                            imageSource: metadataLookup.coverPreviewUrl
                            preferredWidth: ui.du(Tokens.compareCoverWidth)
                            preferredHeight: ui.du(Tokens.compareCoverWidth * Tokens.coverAspect)
                            scalingMethod: ScalingMethod.AspectFit
                        }
                    }
                }
                Label {
                    text: metadataLookup.coverNote.length > 0 ? metadataLookup.coverNote : qsTr("Open Library has no cover for this book.")
                    visible: metadataLookup.coverPreviewUrl.length === 0
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
                CheckBox {
                    id: coverBox
                    text: qsTr("Use this cover")
                    visible: metadataLookup.coverPreviewUrl.length > 0
                }

                Button {
                    text: qsTr("Save the ticked changes")
                    topMargin: ui.du(Tokens.sectionBreak)
                    enabled: !metadataLookup.busy && !libraryQueue.busy
                    onClicked: {
                        var n = page.tickedCount();
                        if (n === 0) {
                            if (!page.noneDialogOpen) {
                                page.noneDialogOpen = true;
                                page.modalStateChanged(true);
                            }
                            noneDialog.show();
                            return;
                        }
                        applyDialog.body = qsTr("Save %1 ticked change(s) to this book? Changed fields are kept when the book is rebuilt.").arg(n);
                        if (!page.applyDialogOpen) {
                            page.applyDialogOpen = true;
                            page.modalStateChanged(true);
                        }
                        applyDialog.show();
                    }
                }
                Button {
                    text: qsTr("Back to the results")
                    enabled: !metadataLookup.busy
                    onClicked: page.previewing = false
                }
            }
        }
    }

    attachedObjects: [
        ArrayDataModel { id: candidateModel },
        SystemDialog {
            id: applyDialog
            title: qsTr("Save changes")
            confirmButton.label: qsTr("Save")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (page.applyDialogOpen) {
                    page.applyDialogOpen = false;
                    page.modalStateChanged(false);
                }
                if (value === SystemUiResult.ConfirmButtonSelection) {
                    metadataLookup.apply(titleBox.checked && titleBox.enabled,
                                         authorBox.checked && authorBox.enabled,
                                         isbnBox.checked && isbnBox.enabled,
                                         languageBox.checked && languageBox.enabled,
                                         coverBox.checked && metadataLookup.coverPreviewUrl.length > 0);
                }
            }
        },
        SystemDialog {
            id: noneDialog
            title: qsTr("Nothing ticked")
            body: qsTr("Tick at least one change to save, or go back.")
            confirmButton.label: qsTr("OK")
            onFinished: {
                if (page.noneDialogOpen) {
                    page.noneDialogOpen = false;
                    page.modalStateChanged(false);
                }
            }
        },
        QtQuick.Connections {
            target: metadataLookup
            onCandidatesChanged: page.fillCandidates()
            onPreviewChanged: {
                if (metadataLookup.previewReady) {
                    page.fillPreview();
                }
            }
            onApplyFinished: {
                if (ok) {
                    page.done();
                }
            }
            // Turned off in Settings while the page is open: there is nothing to show.
            onSettingChanged: {
                if (!metadataLookup.enabled) {
                    page.previewing = false;
                }
            }
        }
    ]

    // Leaving the page stops a running request and removes the downloaded cover.
    QtQuick.Component.onDestruction: {
        if (page.applyDialogOpen) {
            page.applyDialogOpen = false;
            page.modalStateChanged(false);
        }
        if (page.noneDialogOpen) {
            page.noneDialogOpen = false;
            page.modalStateChanged(false);
        }
        metadataLookup.cancel();
    }
}

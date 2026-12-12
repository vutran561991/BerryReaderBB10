import bb.cascades 1.3
import bb.cascades.pickers 1.0
import bb.system 1.2
// QtQuick types (Connections) are only available through an import; aliased so its ListView and
// other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Reading fonts: the built-in fonts (System default, Literata, Noto Serif, Noto Sans)
// and the user's own TTF/OTF fonts. A tap chooses the reading font; a long press offers Preview
// (the Vietnamese sample in that font, signal `previewRequested`, opened by main.qml; only when no
// book is open in a reader below, which the chosen font already shows on return) and, for a
// custom font, Remove (with confirmation). Import, checks and removal run in fontManager (C++) on
// its worker thread; this page only shows its state.
Page {
    id: page
    objectName: "fontsPage"
    signal previewRequested(string fontId)
    signal modalStateChanged(bool open)
    // Draft mode (the Typography Sheet): a tap does not change the reading font, it reports the
    // choice with `fontChosen` and the Sheet keeps it in its draft until Apply.
    property bool draftMode: false
    property string draftFontId: ""
    signal fontChosen(string fontId)
    property string removeId: ""
    property bool fontPickerOpen: false
    property bool removeDialogOpen: false
    // Set by main.qml: false while a reader page is open below this page.
    property bool previewAllowed: true

    // Copies the fonts with the "In use" mark worked out here, so the list items read only
    // ListItem.data and their ListView (context properties inside a ListItemComponent are avoided).
    function fill() {
        fontModel.clear();
        var list = fontManager.fonts;
        for (var i = 0; i < list.length; ++i) {
            var font = list[i];
            fontModel.append({
                "fontId": font.fontId,
                "name": font.name,
                "kind": font.kind,
                "available": font.available,
                "vietnamese": font.vietnamese,
                "inUse": font.fontId === (page.draftMode ? page.draftFontId : readerSettings.fontId)
            });
        }
    }
    function confirmRemove(fontId, name) {
        page.removeId = fontId;
        removeDialog.body = qsTr("Remove the font \"%1\"? Books that use it switch to Literata.").arg(name);
        if (!page.removeDialogOpen) {
            page.removeDialogOpen = true;
            page.modalStateChanged(true);
        }
        removeDialog.show();
    }

    titleBar: TitleBar { title: qsTr("Fonts") }

    Container {
        layout: StackLayout {}
        // Label has no padding on 10.3 ("Padding is not supported for this control", device log
        // 2026-12-01): the padding is on a Container around the two labels.
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            Label {
                text: qsTr("Tap a font to read with it. Long-press for Preview or Remove.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: fontManager.message
                visible: fontManager.message.length > 0
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
        ListView {
            id: fontList
            dataModel: fontModel
            onTriggered: {
                var font = fontModel.data(indexPath);
                if (!font.available) {
                    return;
                }
                if (page.draftMode) {
                    page.fontChosen(font.fontId);
                    return;
                }
                debugLog.log("ui", "reading font " + font.fontId);
                readerSettings.setFontId(font.fontId);
            }
            property bool previewAllowed: page.previewAllowed
            // Removal waits while the font worker imports or removes a font.
            property bool busy: fontManager.busy
            function preview(fontId) { page.previewRequested(fontId); }
            function remove(fontId, name) { page.confirmRemove(fontId, name); }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    StandardListItem {
                        id: fontItem
                        imageSpaceReserved: false
                        // The name comes from a user font file (untrusted): shown literally.
                        textFormat: TextFormat.Plain
                        title: ListItem.data.name
                        description: !ListItem.data.available ? qsTr("Unavailable: Literata is used instead")
                                     : ListItem.data.kind === "custom"
                                       ? (ListItem.data.vietnamese ? qsTr("Your font, with Vietnamese letters")
                                                                   : qsTr("Your font, some Vietnamese letters missing"))
                                       : ListItem.data.kind === "system" ? qsTr("The device font")
                                       : qsTr("Built-in font")
                        status: ListItem.data.inUse ? qsTr("In use") : ""
                        contextActions: [
                            // No title: the header would show the file's font name and ActionSet has no textFormat.
                            ActionSet {
                                ActionItem {
                                    title: qsTr("Preview")
                                    enabled: fontItem.ListItem.data.available && fontItem.ListItem.view.previewAllowed
                                    onTriggered: fontItem.ListItem.view.preview(fontItem.ListItem.data.fontId)
                                }
                                DeleteActionItem {
                                    title: qsTr("Remove")
                                    enabled: fontItem.ListItem.data.kind === "custom" && !fontItem.ListItem.view.busy
                                    onTriggered: fontItem.ListItem.view.remove(fontItem.ListItem.data.fontId, fontItem.title)
                                }
                            }
                        ]
                    }
                }
            ]
        }
    }

    actions: [
        ActionItem {
            title: qsTr("Import font")
            imageSource: "asset:///icons/action/plus.png"
            enabled: !fontManager.busy
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: fontPicker.open()
        }
    ]

    // The "In use" mark follows the draft font in draft mode.
    onDraftFontIdChanged: page.fill()

    attachedObjects: [
        ArrayDataModel { id: fontModel },
        // TrueType and OpenType files from any folder; the file is checked before it is stored.
        FilePicker {
            id: fontPicker
            type: FileType.Other
            title: qsTr("Choose a font")
            filter: ["*.ttf", "*.otf", "*.TTF", "*.OTF"]
            onPickerOpened: {
                if (!page.fontPickerOpen) {
                    page.fontPickerOpen = true;
                    page.modalStateChanged(true);
                }
            }
            onPickerClosed: {
                if (page.fontPickerOpen) {
                    page.fontPickerOpen = false;
                    page.modalStateChanged(false);
                }
            }
            onFileSelected: {
                debugLog.log("fonts", "picked a font file");
                fontManager.importFont(selectedFiles[0]);
            }
        },
        SystemDialog {
            id: removeDialog
            title: qsTr("Remove font")
            confirmButton.label: qsTr("Remove")
            cancelButton.label: qsTr("Cancel")
            onFinished: {
                if (page.removeDialogOpen) {
                    page.removeDialogOpen = false;
                    page.modalStateChanged(false);
                }
                if (value === SystemUiResult.ConfirmButtonSelection && page.removeId.length > 0) {
                    fontManager.removeFont(page.removeId);
                }
                page.removeId = "";
            }
        },
        QtQuick.Connections {
            target: fontManager
            onFontsChanged: page.fill()
        },
        QtQuick.Connections {
            target: readerSettings
            // The "In use" mark follows the setting.
            onChanged: page.fill()
        }
    ]

    onCreationCompleted: {
        page.fill();
        debugLog.log("nav", "FontsPage created");
    }

    QtQuick.Component.onDestruction: {
        if (page.fontPickerOpen) {
            page.fontPickerOpen = false;
            page.modalStateChanged(false);
        }
        if (page.removeDialogOpen) {
            page.removeDialogOpen = false;
            page.modalStateChanged(false);
        }
    }
}

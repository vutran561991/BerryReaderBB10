import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Component) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "StyleDraft.js" as StyleDraft
import "UiTokens.js" as Tokens

// Typography Sheet: one isolated draft of the reading style. Nothing
// reaches the reader or the stored settings until Apply: Cancel (or closing the Sheet any other
// way) drops the draft and the sample; Apply asks readerSettings.commitStyle() once and closes
// only when it says ok, otherwise the Sheet stays open and shows why. The sample on top is painted
// by the engine on its own bounded path (readerSettings.previewStyle), never on the reading page.
// The Sheet is created once by main.qml and reused (never destroyed in its own signal, R5);
// `modalStateChanged` holds the reader's input capture off while it is open.
Sheet {
    id: sheet
    objectName: "typographySheet"

    // The draft (a plain object, see StyleDraft.js), replaced as a whole on every change.
    property variant draft: StyleDraft.fromMap(readerSettings.currentDraft())
    // False while the draft is being loaded, so controls that follow it do not write it back.
    property bool ready: false
    property bool modalHeld: false
    // The nested page that shows the draft (Paragraph layout), null when the root page is on top.
    property variant subPage: null

    signal modalStateChanged(bool open)

    // Loads the committed style into the draft and opens the Sheet.
    function openWithDraft() {
        sheet.ready = false;
        while (nav.count() > 1) {
            nav.pop();
        }
        sheet.draft = StyleDraft.fromMap(readerSettings.currentDraft());
        sheet.ready = true;
        debugLog.act("typo open font=" + sheet.draft.font + " size=" + sheet.draft.fontSize + " line=" + sheet.draft.lineHeight);
        preview.activate();
        preview.show(sheet.draft);
        sheet.open();
    }

    function setKey(key, value) {
        if (!sheet.ready || sheet.draft[key] === value) {
            return;
        }
        // Sliders are not traced per tick of the drag: apply and cancel report the final values.
        if (key !== "fontSize" && key !== "lineHeight") {
            debugLog.act("typo set " + key + "=" + value);
        }
        sheet.draft = StyleDraft.withValue(sheet.draft, key, value);
        if (sheet.subPage) {
            sheet.subPage.draft = sheet.draft;
        }
        preview.show(sheet.draft);
    }

    // Untranslated codes of readerSettings.commitStyle() become text here.
    function errorText(code) {
        if (code === "unknownFont") {
            return qsTr("This font is not available. Choose another one.");
        }
        if (code === "paperNotReadable") {
            return qsTr("The colours of this paper are not readable. Choose other colours.");
        }
        if (code === "invalidNumber") {
            return qsTr("A value is not a valid number.");
        }
        return qsTr("The settings could not be saved. Nothing was changed.");
    }

    function apply() {
        var result = readerSettings.commitStyle(sheet.draft);
        debugLog.act("typo apply ok=" + result.ok + (result.ok ? "" : " error=" + result.error)
                     + " font=" + sheet.draft.font + " size=" + sheet.draft.fontSize + " line=" + sheet.draft.lineHeight);
        if (result.ok) {
            sheet.close();
        } else {
            debugLog.log("ui", "typography apply refused: " + result.error);
            failToast.body = sheet.errorText(result.error);
            failToast.show();
        }
    }

    function openFonts() {
        debugLog.act("typo fonts open");
        var page = fontsDef.createObject();
        page.draftMode = true;
        page.draftFontId = sheet.draft.font;
        page.previewAllowed = false;
        // Choosing a font changes the draft and its sample only, never the live reader.
        page.fontChosen.connect(function (fontId) {
            sheet.setKey("font", fontId);
            page.draftFontId = fontId;
        });
        page.modalStateChanged.connect(sheet.modalStateChanged);
        nav.push(page);
    }

    function openParagraphLayout() {
        debugLog.act("typo paragraph open");
        var page = paragraphDef.createObject();
        page.draft = sheet.draft;
        page.valueChanged.connect(sheet.setKey);
        sheet.subPage = page;
        nav.push(page);
    }

    onOpened: {
        if (!sheet.modalHeld) {
            sheet.modalHeld = true;
            sheet.modalStateChanged(true);
        }
    }
    onClosed: {
        debugLog.act("typo closed");
        // Whatever closed the Sheet (Cancel, Apply, system Back): the draft and the sample go.
        preview.release();
        if (sheet.modalHeld) {
            sheet.modalHeld = false;
            sheet.modalStateChanged(false);
        }
    }

    NavigationPane {
        id: nav
        onTopChanged: {
            if (nav.top === mainPage) {
                sheet.subPage = null;
            }
        }
        onPopTransitionEnded: page.destroy()

        Page {
            id: mainPage
            titleBar: TitleBar {
                title: qsTr("Typography")
                dismissAction: ActionItem {
                    title: qsTr("Cancel")
                    imageSource: "asset:///icons/close.png"
                    onTriggered: {
                        debugLog.act("typo cancel size=" + sheet.draft.fontSize + " line=" + sheet.draft.lineHeight);
                        sheet.close();
                    }
                }
                acceptAction: ActionItem {
                    title: qsTr("Apply")
                    imageSource: "asset:///icons/check.png"
                    onTriggered: sheet.apply()
                }
            }
            ScrollView {
                Container {
                    layout: StackLayout {}
                    leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
                    topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

                    StylePreview { id: preview }

                    SettingsRow {
                        topMargin: ui.du(Tokens.sectionGap)
                        title: qsTr("Typeface")
                        value: fontManager.fontName(sheet.draft.font)
                        onClicked: sheet.openFonts()
                    }
                    SliderRow {
                        topMargin: ui.du(Tokens.sectionGap)
                        title: qsTr("Text size")
                        valueText: sheet.draft.fontSize
                        fromValue: 12
                        toValue: 60
                        value: sheet.draft.fontSize
                        startText: qsTr("Small")
                        endText: qsTr("Large")
                        onMoved: sheet.setKey("fontSize", Math.round(newValue))
                    }
                    SliderRow {
                        topMargin: ui.du(Tokens.sectionGap)
                        title: qsTr("Line spacing")
                        valueText: (sheet.draft.lineHeight / 100).toFixed(2)
                        fromValue: 100
                        toValue: 250
                        value: sheet.draft.lineHeight
                        startText: qsTr("Tight")
                        endText: qsTr("Open")
                        onMoved: sheet.setKey("lineHeight", Math.round(newValue / 5) * 5)
                    }
                    SettingsRow {
                        title: qsTr("Paragraph layout")
                        onClicked: sheet.openParagraphLayout()
                    }
                    Label {
                        text: qsTr("Changes apply to every book and keep your place in the text.")
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                    }
                }
            }
        }
    }

    attachedObjects: [
        ComponentDefinition { id: fontsDef; source: "FontsPage.qml" },
        ComponentDefinition { id: paragraphDef; source: "ParagraphLayoutPage.qml" },
        SystemToast { id: failToast }
    ]

    QtQuick.Component.onDestruction: {
        if (sheet.modalHeld) {
            sheet.modalHeld = false;
            sheet.modalStateChanged(false);
        }
    }
}

import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Component) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "StyleDraft.js" as StyleDraft
import "UiTokens.js" as Tokens

// Paper Sheet: Classic, Warm, White, Night or Custom. Same contract
// as TypographySheet: an isolated draft, a sample painted off the reading page, Apply commits once
// through readerSettings.commitStyle() and closes only on success, Cancel or any other close drops
// the draft. Paper is colour only, so applying never repaginates. A custom pair below 4.5:1
// contrast disables Apply and says why (the check is the core function, asked through
// readerSettings.paperIsReadable). Created once by main.qml and reused.
// The single preview surface (C++ `stylePreview`) shows one sample at a time: the root page has one,
// the Custom colours page has its own, and the Sheet hands the surface over on push and on pop
// (see openCustom and the nav's onTopChanged), so only one ImageView is ever attached.
Sheet {
    id: sheet
    objectName: "paperSheet"

    property variant draft: StyleDraft.fromMap(readerSettings.currentDraft())
    property bool ready: false
    property bool modalHeld: false
    // The Custom colours page while it is pushed (it owns the sample then), null otherwise.
    property variant customPage: null
    // Apply is allowed unless the custom pair cannot be read.
    property bool canApply: sheet.draft.paper !== "custom" || readerSettings.paperIsReadable(sheet.draft.paperCustom)

    signal modalStateChanged(bool open)

    // No paper radio stays on while the paper is custom: every `selected` binding turns false, but the
    // group may keep its old index. The null selectedValue this causes is ignored by the group handler.
    function syncRadios() {
        if (sheet.draft.paper === "custom") {
            paperGroup.resetSelectedIndex();
        }
    }

    function openWithDraft() {
        sheet.ready = false;
        while (nav.count() > 1) {
            nav.pop();
        }
        sheet.draft = StyleDraft.fromMap(readerSettings.currentDraft());
        sheet.syncRadios();
        sheet.ready = true;
        debugLog.act("paper open paper=" + sheet.draft.paper + " controls=" + sheet.draft.paperCustomControls);
        preview.activate();
        preview.show(sheet.draft);
        sheet.open();
    }

    // The sample that is on screen: the one of the Custom colours page while it is on top.
    function activePreview() {
        return sheet.customPage ? sheet.customPage.preview : preview;
    }

    function setDraft(next) {
        sheet.draft = next;
        sheet.syncRadios();
        sheet.activePreview().show(next);
    }

    // Picking Custom the first time needs a pair: the middle of both controls (positions 50 and 50,
    // remembered in the draft with it).
    function selectPaper(paper) {
        if (!sheet.ready || sheet.draft.paper === paper) {
            return;
        }
        debugLog.act("paper select to=" + paper);
        var next = StyleDraft.withValue(sheet.draft, "paper", paper);
        if (paper === "custom" && next.paperCustom.length === 0) {
            var middle = readerSettings.customPaperFromControls(50, 50);
            next = StyleDraft.withValue(StyleDraft.withValue(next, "paperCustom", middle.pair), "paperCustomControls", middle.controls);
        }
        sheet.setDraft(next);
    }

    // The Custom colours page reports the resolved pair and the control positions it came from; both
    // go into the draft together (the draft is the only state: Back and reopen read it again).
    function setPair(pair, controls) {
        var next = StyleDraft.withValue(sheet.draft, "paperCustom", pair);
        next = StyleDraft.withValue(next, "paperCustomControls", controls);
        sheet.setDraft(StyleDraft.withValue(next, "paper", "custom"));
    }

    function errorText(code) {
        if (code === "paperNotReadable") {
            return qsTr("The colours of this paper are not readable. Choose other colours.");
        }
        return qsTr("The settings could not be saved. Nothing was changed.");
    }

    function apply() {
        var result = readerSettings.commitStyle(sheet.draft);
        debugLog.act("paper apply ok=" + result.ok + (result.ok ? "" : " error=" + result.error) + " paper=" + sheet.draft.paper
                     + " pair=" + sheet.draft.paperCustom + " controls=" + sheet.draft.paperCustomControls);
        if (result.ok) {
            sheet.close();
        } else {
            debugLog.log("ui", "paper apply refused: " + result.error);
            failToast.body = sheet.errorText(result.error);
            failToast.show();
        }
    }

    function openCustom() {
        debugLog.act("paper custom open");
        sheet.selectPaper("custom");
        var page = customDef.createObject();
        page.pairChosen.connect(sheet.setPair);
        page.load(readerSettings.paperControlsFor(sheet.draft.paperCustomControls, sheet.draft.paperCustom));
        // Hand-over: the root sample lets go of the surface before the page's sample takes it.
        preview.suspend();
        sheet.customPage = page;
        nav.push(page);
        page.preview.activate();
        page.preview.show(sheet.draft);
    }

    // Back (or the system back) to the root: the page's sample gives the surface back.
    function returnToRoot() {
        var page = sheet.customPage;
        if (!page) {
            return;
        }
        sheet.customPage = null;
        debugLog.act("custom back");
        page.preview.suspend();
        preview.activate();
        preview.show(sheet.draft);
    }

    onOpened: {
        if (!sheet.modalHeld) {
            sheet.modalHeld = true;
            sheet.modalStateChanged(true);
        }
    }
    onClosed: {
        debugLog.act("paper closed");
        // Whichever sample owns the surface, it is released; the page itself is popped on reopen.
        if (sheet.customPage) {
            sheet.customPage.preview.release();
            sheet.customPage = null;
        }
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
                sheet.returnToRoot();
            }
        }
        onPopTransitionEnded: page.destroy()

        Page {
            id: mainPage
            titleBar: TitleBar {
                title: qsTr("Paper")
                dismissAction: ActionItem {
                    title: qsTr("Cancel")
                    imageSource: "asset:///icons/close.png"
                    onTriggered: {
                        debugLog.act("paper cancel");
                        sheet.close();
                    }
                }
                acceptAction: ActionItem {
                    title: qsTr("Apply")
                    imageSource: "asset:///icons/check.png"
                    enabled: sheet.canApply
                    onTriggered: sheet.apply()
                }
            }
            ScrollView {
                Container {
                    layout: StackLayout {}
                    leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
                    topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

                    StylePreview { id: preview }

                    RadioGroup {
                        id: paperGroup
                        topMargin: ui.du(Tokens.sectionGap)
                        Option { text: qsTr("Classic"); description: qsTr("Neutral paper"); imageSource: "asset:///paper/classic.png"; value: "classic"; selected: sheet.draft.paper === "classic" }
                        Option { text: qsTr("Warm"); description: qsTr("Warm tone"); imageSource: "asset:///paper/warm.png"; value: "warm"; selected: sheet.draft.paper === "warm" }
                        Option { text: qsTr("White"); description: qsTr("Bright page"); imageSource: "asset:///paper/white.png"; value: "white"; selected: sheet.draft.paper === "white" }
                        Option { text: qsTr("Night"); description: qsTr("Low glare"); imageSource: "asset:///paper/night.png"; value: "night"; selected: sheet.draft.paper === "night" }
                        onSelectedValueChanged: {
                            if (typeof selectedValue === "string") { // a deselected group (custom paper) reports no string
                                sheet.selectPaper(selectedValue);
                            }
                        }
                    }
                    SettingsRow {
                        title: qsTr("Custom colours")
                        value: sheet.draft.paper === "custom" ? qsTr("In use") : ""
                        onClicked: sheet.openCustom()
                    }
                    Label {
                        text: qsTr("These colours are too close to read comfortably. Choose other colours.")
                        visible: !sheet.canApply
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                    }
                    Label {
                        text: qsTr("Paper only changes colours; the text keeps its place.")
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                    }
                }
            }
        }
    }

    attachedObjects: [
        ComponentDefinition { id: customDef; source: "CustomPaperPage.qml" },
        SystemToast { id: failToast }
    ]

    QtQuick.Component.onDestruction: {
        if (sheet.modalHeld) {
            sheet.modalHeld = false;
            sheet.modalStateChanged(false);
        }
    }
}

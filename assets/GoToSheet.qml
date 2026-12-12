import bb.cascades 1.3
// QtQuick types (Component) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Go to location Sheet: a slider over the whole book. Dragging only
// changes a local number and the label under it (readingSession.bookTargetPreview: arithmetic, no
// seek, no layout); the reader behind does not move until Go, which calls
// readingSession.goToBookPermille() once and closes. "Return to previous location" is offered while
// readingSession.hasPrevious (one step, kept in memory until the book closes). Created once by
// main.qml and reused (never destroyed in its own signal, R5); `modalStateChanged` holds the
// reader's input capture off while it is open.
Sheet {
    id: sheet
    objectName: "goToSheet"

    // Target position, whole-book permille 0..1000.
    property int target: 0
    // Answer of bookTargetPreview(target); `known` is false when the book has no known length.
    property variant info: ({ "known": false })
    property bool modalHeld: false

    signal modalStateChanged(bool open)

    onTargetChanged: sheet.info = readingSession.bookTargetPreview(sheet.target)

    // Reads the preview again, only while the Sheet is open.
    function refreshInfo() {
        if (sheet.modalHeld) {
            sheet.info = readingSession.bookTargetPreview(sheet.target);
        }
    }

    // Starts at the current position and opens the Sheet.
    function openAtCurrent() {
        sheet.target = readingSession.bookPermille >= 0 ? readingSession.bookPermille : 0;
        sheet.info = readingSession.bookTargetPreview(sheet.target);
        debugLog.act("goto open permille=" + sheet.target + " known=" + (sheet.info.known === true));
        sheet.open();
    }

    function go() {
        debugLog.log("ui", "go to location permille " + sheet.target);
        debugLog.act("goto go permille=" + sheet.target + " known=" + (sheet.info.known === true));
        readingSession.goToBookPermille(sheet.target);
        sheet.close();
    }

    onOpened: {
        if (!sheet.modalHeld) {
            sheet.modalHeld = true;
            sheet.modalStateChanged(true);
        }
    }
    onClosed: {
        if (sheet.modalHeld) {
            sheet.modalHeld = false;
            sheet.modalStateChanged(false);
        }
    }

    Page {
        titleBar: TitleBar {
            title: qsTr("Go to location")
            dismissAction: ActionItem {
                title: qsTr("Cancel")
                imageSource: "asset:///icons/close.png"
                onTriggered: {
                    debugLog.act("goto cancel target=" + sheet.target);
                    sheet.close();
                }
            }
            acceptAction: ActionItem {
                title: qsTr("Go")
                imageSource: "asset:///icons/check.png"
                enabled: sheet.info.known === true && sheet.info.ready === true
                onTriggered: sheet.go()
            }
        }
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            // Centred block: the big percent, then the chapter title (or "Chapter N" only when the
            // title is empty; the spine number counts front matter, so no "Chapter N ·" prefix).
            Label {
                text: sheet.info.known === true ? sheet.info.percent + "%" : ""
                textFormat: TextFormat.Plain
                visible: sheet.info.known === true
                horizontalAlignment: HorizontalAlignment.Center
                textStyle.base: SystemDefaults.TextStyles.BigText
                textStyle.textAlign: TextAlign.Center
            }
            Label {
                text: sheet.info.known === true
                      ? (sheet.info.chapterTitle.length > 0 ? sheet.info.chapterTitle
                                                            : qsTr("Chapter %1").arg(sheet.info.spineIndex + 1))
                      : qsTr("The length of this book is not known, so a position cannot be chosen.")
                textFormat: TextFormat.Plain
                multiline: true
                horizontalAlignment: HorizontalAlignment.Center
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
                textStyle.color: Color.create(Tokens.colorTextSecondary)
                textStyle.textAlign: TextAlign.Center
            }
            // The owner keeps the value: the drag only moves the local target (preview, no seek).
            SliderRow {
                topMargin: ui.du(Tokens.sectionGap)
                title: qsTr("Book position")
                valueText: sheet.info.known === true ? sheet.info.percent + "%" : ""
                fromValue: 0
                toValue: 1000
                value: sheet.target
                enabled: sheet.info.known === true
                onMoved: sheet.target = Math.round(newValue)
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                topMargin: ui.du(Tokens.sectionGap)
                Button {
                    text: qsTr("Start")
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                    enabled: sheet.info.known === true
                    onClicked: {
                        debugLog.act("goto start");
                        sheet.target = 0;
                    }
                }
                Button {
                    text: qsTr("End")
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                    enabled: sheet.info.known === true
                    onClicked: {
                        debugLog.act("goto end");
                        sheet.target = 1000;
                    }
                }
            }
            // No percent: the session keeps only the previous anchor, not its position.
            SettingsRow {
                title: qsTr("Return to previous location")
                visible: readingSession.hasPrevious
                topMargin: ui.du(Tokens.sectionGap)
                onClicked: {
                    debugLog.act("goto return previous");
                    readingSession.returnToPrevious();
                    sheet.close();
                }
            }
        }
    }

    // The preview is also read again when the page turns ready (or the book changes) while the Sheet
    // is open, so Go does not stay disabled. A refused jump is toasted by main.qml (goToFailed).
    attachedObjects: [
        QtQuick.Connections {
            target: readingSession
            onPageCommitted: sheet.refreshInfo()
            onBookPermilleChanged: sheet.refreshInfo()
            onActiveChanged: sheet.refreshInfo()
        }
    ]

    QtQuick.Component.onDestruction: {
        if (sheet.modalHeld) {
            sheet.modalHeld = false;
            sheet.modalStateChanged(false);
        }
    }
}

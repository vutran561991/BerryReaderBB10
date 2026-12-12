import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Customizable controls, opened from Settings. Each drop-down gives one
// input a reader action; controlSettings (C++) stores the choice and hands it to the input
// controller at once, so the next key press or tap uses it (no restart). Keyboard swipes are not
// listed: they stay off until they are checked on a device.
// The "Volume keys" switch is stored: with it off the volume buttons do not turn pages.
Page {
    id: page
    objectName: "controlsPage"
    // Ignore selection signals fired while the initial options are being set.
    property bool ready: false

    // A choice in one of the drop-downs (value: an action name of core::readerActionName).
    function choose(input, action) {
        if (page.ready && action !== undefined) {
            debugLog.log("ui", "control " + input + "=" + action);
            controlSettings.setAction(input, action);
        }
    }

    titleBar: TitleBar { title: qsTr("Controls") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding); topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            Label {
                text: qsTr("What each key or tap does in the reader")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            // The stored switch (input.volumeKeysEnabled, default on).
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                horizontalAlignment: HorizontalAlignment.Fill
                topPadding: ui.du(1); bottomPadding: ui.du(1)
                Label {
                    text: qsTr("Volume keys")
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                ToggleButton {
                    checked: controlSettings.volumeKeysEnabled
                    onCheckedChanged: {
                        if (page.ready && checked !== controlSettings.volumeKeysEnabled) {
                            debugLog.log("ui", "volume keys " + checked);
                            controlSettings.setVolumeKeysEnabled(checked);
                        }
                    }
                }
            }
            DropDown {
                title: qsTr("Space")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.space === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.space === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.space === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.space === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.space === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.space === "toggleChrome" }
                onSelectedValueChanged: page.choose("space", selectedValue)
            }
            DropDown {
                title: qsTr("Shift+Space")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.shiftSpace === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.shiftSpace === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.shiftSpace === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.shiftSpace === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.shiftSpace === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.shiftSpace === "toggleChrome" }
                onSelectedValueChanged: page.choose("shiftSpace", selectedValue)
            }
            DropDown {
                title: qsTr("Volume up")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.volumeUp === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.volumeUp === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.volumeUp === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.volumeUp === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.volumeUp === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.volumeUp === "toggleChrome" }
                onSelectedValueChanged: page.choose("volumeUp", selectedValue)
            }
            DropDown {
                title: qsTr("Volume down")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.volumeDown === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.volumeDown === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.volumeDown === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.volumeDown === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.volumeDown === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.volumeDown === "toggleChrome" }
                onSelectedValueChanged: page.choose("volumeDown", selectedValue)
            }
            DropDown {
                title: qsTr("Tap on the left side")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.tapLeft === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.tapLeft === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.tapLeft === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.tapLeft === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.tapLeft === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.tapLeft === "toggleChrome" }
                onSelectedValueChanged: page.choose("tapLeft", selectedValue)
            }
            DropDown {
                title: qsTr("Tap in the middle")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.tapCentre === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.tapCentre === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.tapCentre === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.tapCentre === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.tapCentre === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.tapCentre === "toggleChrome" }
                onSelectedValueChanged: page.choose("tapCentre", selectedValue)
            }
            DropDown {
                title: qsTr("Tap on the right side")
                Option { text: qsTr("Nothing"); value: "none"; selected: controlSettings.actions.tapRight === "none" }
                Option { text: qsTr("Previous page"); value: "prevPage"; selected: controlSettings.actions.tapRight === "prevPage" }
                Option { text: qsTr("Next page"); value: "nextPage"; selected: controlSettings.actions.tapRight === "nextPage" }
                Option { text: qsTr("Previous chapter"); value: "prevChapter"; selected: controlSettings.actions.tapRight === "prevChapter" }
                Option { text: qsTr("Next chapter"); value: "nextChapter"; selected: controlSettings.actions.tapRight === "nextChapter" }
                Option { text: qsTr("Fullscreen on/off"); value: "toggleChrome"; selected: controlSettings.actions.tapRight === "toggleChrome" }
                onSelectedValueChanged: page.choose("tapRight", selectedValue)
            }
            Button {
                text: qsTr("Restore default controls")
                enabled: !controlSettings.defaultControls
                onClicked: {
                    debugLog.log("ui", "controls reset");
                    controlSettings.resetControls();
                }
            }
            Label {
                text: qsTr("Changes apply at once. With Volume keys off, the volume buttons do not turn pages.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }

    onCreationCompleted: {
        page.ready = true;
        debugLog.log("nav", "ControlsPage created");
    }
}

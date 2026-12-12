import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Resource use: the performance profile (Balanced or Eco) and "Animate page
// turns", bound to the existing readerSettings (performanceProfile, smoothPageStep); nothing new is
// stored. No CPU, battery or run-time numbers are shown: the targets of the processing plan are
// not measurements. Eco prepares fewer pages ahead and never animates (the hint says so). The
// sentence about processing pausing in the background is always shown: it is true in code
// (ProcessingQueue::onAppBackground, processingqueue.cpp:612-617).
Page {
    id: page
    objectName: "resourceUsePage"
    // Ignore selection signals fired while the initial option is being set.
    property bool ready: false

    titleBar: TitleBar { title: qsTr("Performance profile") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            bottomPadding: ui.du(Tokens.pagePadding)

            Header { title: qsTr("Profile") }
            RadioGroup {
                Option {
                    text: qsTr("Balanced")
                    description: qsTr("Keep reading responsive while preparing pages ahead")
                    value: "balanced"
                    selected: readerSettings.performanceProfile === "balanced"
                }
                Option {
                    text: qsTr("Eco")
                    description: qsTr("Prepare fewer pages ahead and turn pages without animation")
                    value: "eco"
                    selected: readerSettings.performanceProfile === "eco"
                }
                onSelectedValueChanged: {
                    if (page.ready && selectedValue !== undefined && selectedValue !== readerSettings.performanceProfile) {
                        debugLog.log("ui", "performance profile " + selectedValue);
                        readerSettings.setPerformanceProfile(selectedValue);
                    }
                }
            }

            Header { title: qsTr("Reading") }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                horizontalAlignment: HorizontalAlignment.Fill
                topPadding: ui.du(1); bottomPadding: ui.du(1)
                Label {
                    text: qsTr("Animate page turns")
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                ToggleButton {
                    checked: readerSettings.smoothPageStep
                    onCheckedChanged: {
                        if (page.ready && checked !== readerSettings.smoothPageStep) {
                            debugLog.log("ui", "animated page step " + checked);
                            readerSettings.setSmoothPageStep(checked);
                        }
                    }
                }
            }
            Label {
                text: qsTr("Scroll mode only. Off by default: a page step jumps at once. Turn it on to glide to the next part; it can lag on slow pages, and Eco never animates.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: qsTr("Processing pauses while the app is in the background.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: qsTr("Power use depends on the device and the workload.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: Color.create(Tokens.colorTextSecondary)
            }
        }
    }

    onCreationCompleted: page.ready = true
}

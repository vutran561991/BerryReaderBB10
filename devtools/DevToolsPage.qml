import bb.cascades 1.3
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick

// Developer tools / self-test page (phase T1). Debug builds only: this file is
// packaged by the Device-Debug configuration of bar-descriptor.xml, and it is created
// from C++ (SelfTest::createPage), which exists only when BR_DEVTOOLS is defined.
// Context objects: selfTest (runner, results, export) and debugLog.
Page {
    id: page
    // main.qml must not destroy() this page when it is popped; SelfTest owns and reuses it.
    property bool devToolsPage: true
    property bool ready: false
    property string exportMessage: ""
    signal screenshotRequested()

    titleBar: TitleBar { title: qsTr("Developer tools") }

    // Display text for a status name; the names in the export stay English.
    function statusText(item) {
        if (item.running) {
            return qsTr("RUNNING");
        }
        switch (item.status) {
        case "PASS": return qsTr("PASS");
        case "FAIL": return qsTr("FAIL");
        case "SKIPPED": return qsTr("SKIPPED");
        case "MANUAL": return qsTr("MANUAL");
        default: return qsTr("NOT RUN");
        }
    }
    function verdictText(verdict) {
        switch (verdict) {
        case "PASS": return qsTr("PASS");
        case "FAIL": return qsTr("FAIL");
        default: return qsTr("INCOMPLETE");
        }
    }
    // The native renderer monitor: pulled on demand, never polled (a static page costs nothing).
    function refreshDiagnostics() {
        var text = selfTest.nativeDiagnostics();
        diagnostics.text = text == "" ? qsTr("No native diagnostics recorded yet") : text;
    }
    function refresh() {
        page.refreshDiagnostics();
        model.clear();
        model.append(selfTest.snapshot());
        var s = selfTest.summary();
        summary.text = qsTr("Result: %1 (pass %2, fail %3, skipped %4, not run %5, manual %6)")
            .arg(verdictText(s.verdict)).arg(s.pass).arg(s.fail).arg(s.skipped).arg(s.notRun).arg(s.manual);
    }

    actions: [
        ActionItem {
            title: qsTr("Run all")
            imageSource: "asset:///icons/action/play.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: !selfTest.busy
            onTriggered: {
                debugLog.log("ui", "devtools run all");
                page.exportMessage = "";
                selfTest.runAll();
            }
        },
        ActionItem {
            title: qsTr("Export JSON")
            imageSource: "asset:///icons/action/export.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            enabled: !selfTest.busy
            onTriggered: selfTest.exportResults("json")
        },
        ActionItem {
            title: qsTr("Export TXT")
            imageSource: "asset:///icons/action/export.png"
            enabled: !selfTest.busy
            onTriggered: selfTest.exportResults("txt")
        },
        ActionItem {
            title: qsTr("Refresh diagnostics")
            imageSource: "asset:///icons/action/refresh.png"
            onTriggered: page.refreshDiagnostics()
        },
        DeleteActionItem {
            title: qsTr("Reset diagnostics")
            onTriggered: {
                selfTest.resetNativeDiagnostics();
                page.refreshDiagnostics();
            }
        },
        ActionItem {
            title: qsTr("Screenshot")
            imageSource: "asset:///icons/action/camera.png"
            onTriggered: page.screenshotRequested()
        }
    ]

    Container {
        id: root
        layout: StackLayout {}
        // Focus here so Space and Shift+Space reach the native key listener.
        focusPolicy: FocusPolicy.KeyAndTouch
        property real touchStartX: 0
        property real touchStartY: 0

        keyListeners: [
            KeyListener {
                onKeyPressed: {
                    debugLog.log("key", "devtools key=" + event.key + " shift=" + event.shiftPressed);
                    if (event.key == 32) {
                        selfTest.reportEvent(event.shiftPressed ? "shift-space" : "space");
                    }
                }
            }
        ]

        // Captured before children handle the touch, so list scrolling still works.
        // A touch that moves more than 150 px counts as a swipe.
        onTouchCapture: {
            if (event.touchType == TouchType.Down) {
                root.touchStartX = event.windowX;
                root.touchStartY = event.windowY;
            } else if (event.touchType == TouchType.Up) {
                var dx = event.windowX - root.touchStartX;
                var dy = event.windowY - root.touchStartY;
                if (dx * dx + dy * dy > 150 * 150) {
                    debugLog.log("touch", "devtools swipe dx=" + Math.round(dx) + " dy=" + Math.round(dy));
                    selfTest.reportEvent("swipe");
                }
            }
        }

        // The labels outside the list sit in Containers with the same left/right padding as the rows
        // (a Label margin did not move them on the device; the Surface row below uses this pattern).
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(3); rightPadding: ui.du(3); topPadding: ui.du(3)
            Label {
                id: summary
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
            }
            Label {
                text: page.exportMessage
                visible: page.exportMessage != ""
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            // Where the debug log is written (this page exists
            // in developer builds only, so a release build shows no log path).
            Label {
                text: qsTr("Debug log: %1").arg(debugLog.logFile ? debugLog.logFile : qsTr("(not writable)"))
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            leftPadding: ui.du(3); rightPadding: ui.du(3)
            DropDown {
                title: qsTr("Surface")
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                Option { text: "cpu"; value: "cpu"; selected: readerSettings.nativeSurface === "cpu" }
                Option { text: "gpu"; value: "gpu"; selected: readerSettings.nativeSurface === "gpu" }
                onSelectedValueChanged: {
                    if (page.ready && selectedValue !== undefined && selectedValue !== readerSettings.nativeSurface) {
                        readerSettings.setNativeSurface(selectedValue);
                    }
                }
            }
        }

        // GPU chrome overlay probe (moved from the reader overflow): the reader page on the GPU surface
        // then uses the overlay bars. Applies when a reader opens and live while one is open.
        Container {
            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
            leftPadding: ui.du(3); rightPadding: ui.du(3); topPadding: ui.du(1); bottomPadding: ui.du(1)
            Label {
                text: qsTr("GPU chrome overlay probe")
                verticalAlignment: VerticalAlignment.Center
                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            }
            ToggleButton {
                checked: selfTest.gpuOverlayProbe
                onCheckedChanged: {
                    if (page.ready && checked !== selfTest.gpuOverlayProbe) {
                        selfTest.gpuOverlayProbe = checked;
                    }
                }
            }
        }

        ListView {
            id: list
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            dataModel: ArrayDataModel { id: model }
            property bool busy: selfTest.busy
            // Read by the items through ListItem.view (the page paddings, in du).
            property real pad: ui.du(3)
            property real rowTop: ui.du(2)
            property real rowBottom: ui.du(1)
            function runTest(id) {
                debugLog.log("ui", "devtools run " + id);
                page.exportMessage = "";
                selfTest.run(id);
            }
            function statusLabel(item) { return page.statusText(item); }

            listItemComponents: [
                ListItemComponent {
                    // ArrayDataModel::itemType() returns "", so the type must be "" to be used.
                    type: ""
                    Container {
                        // ListItem is attached to this root only: children use testItem.ListItem.
                        id: testItem
                        layout: StackLayout {}
                        leftPadding: testItem.ListItem.view.pad; rightPadding: testItem.ListItem.view.pad
                        topPadding: testItem.ListItem.view.rowTop; bottomPadding: testItem.ListItem.view.rowBottom
                        Container {
                            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                            Label {
                                text: testItem.ListItem.data.title
                                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                                textStyle.base: SystemDefaults.TextStyles.TitleText
                            }
                            Label {
                                text: testItem.ListItem.view.statusLabel(testItem.ListItem.data)
                                verticalAlignment: VerticalAlignment.Center
                            }
                            Button {
                                text: qsTr("Run")
                                preferredWidth: 160
                                enabled: !testItem.ListItem.view.busy
                                onClicked: testItem.ListItem.view.runTest(testItem.ListItem.data.id)
                            }
                        }
                        Label {
                            text: testItem.ListItem.data.hint
                            multiline: true
                            textStyle.base: SystemDefaults.TextStyles.SmallText
                        }
                        // Only for a test that has run: before its first run `details` is the English
                        // placeholder "not run yet", which must not show (the export keeps it).
                        Label {
                            visible: !testItem.ListItem.data.running && (testItem.ListItem.data.status == "PASS"
                                || testItem.ListItem.data.status == "FAIL" || testItem.ListItem.data.status == "SKIPPED"
                                || testItem.ListItem.data.status == "MANUAL")
                            text: testItem.ListItem.data.details
                            multiline: true
                            textStyle.base: SystemDefaults.TextStyles.SmallText
                        }
                        Divider {}
                    }
                }
            ]
        }

        Container {
            layout: StackLayout {}
            leftPadding: ui.du(3); rightPadding: ui.du(3); bottomPadding: ui.du(3)
            Label {
                text: qsTr("Native diagnostics (numbers only)")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            ScrollView {
                maxHeight: 260
                Label {
                    id: diagnostics
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                }
            }
            Label {
                text: qsTr("Vietnamese reference text")
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: selfTest.vietnameseReference
                multiline: true
            }
        }
    }

    attachedObjects: [
        QtQuick.Connections {
            target: selfTest
            onChanged: page.refresh()
            onExported: {
                page.exportMessage = ok ? qsTr("Exported: %1").arg(path) : qsTr("Export failed");
            }
        }
    ]

    onCreationCompleted: {
        page.ready = true;
        debugLog.log("nav", "DevToolsPage created");
        page.refresh();
    }
}

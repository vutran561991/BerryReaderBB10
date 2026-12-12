import bb.cascades 1.3
// QtQuick types (Connections) are only available through an import; aliased so its ListView
// and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// App settings, in groups: READING (Typography, Paper, Reading controls,
// Reopen last book), LIBRARY AND RESOURCES (Resource use, on its own page, and
// Storage), LANGUAGE, and the opt-in Open Library lookup. The pages
// behind the rows open through signals handled by main.qml. There is no "Library folders" row:
// it is in the Library overflow menu (accepted divergence F4). The reader's display surface is
// not set here (developer-only, in DevToolsPage).
Page {
    id: page
    objectName: "settingsPage"
    signal styleRequested()
    signal paperRequested()
    signal controlsRequested()
    signal storageRequested()
    signal resourceRequested()
    // Ignore selection signals fired while the initial option is being set.
    property bool ready: false

    titleBar: TitleBar { title: qsTr("Settings") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            bottomPadding: ui.du(Tokens.pagePadding)

            Header { title: qsTr("Reading") }
            SettingsRow {
                title: qsTr("Typography")
                onClicked: page.styleRequested()
            }
            SettingsRow {
                title: qsTr("Paper")
                onClicked: page.paperRequested()
            }
            // The stored reading mode (reader.paged, default Page mode); the open reader follows it.
            DropDown {
                title: qsTr("Reading mode")
                Option {
                    text: qsTr("Page mode")
                    value: "page"
                    selected: readerSettings.paged
                }
                Option {
                    text: qsTr("Scroll mode")
                    value: "scroll"
                    selected: !readerSettings.paged
                }
                onSelectedValueChanged: {
                    if (page.ready && selectedValue !== undefined
                            && (selectedValue === "page") !== readerSettings.paged) {
                        debugLog.log("ui", "reading mode " + selectedValue);
                        readerSettings.setPaged(selectedValue === "page");
                    }
                }
            }
            SettingsRow {
                title: qsTr("Reading controls")
                onClicked: page.controlsRequested()
            }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                horizontalAlignment: HorizontalAlignment.Fill
                topPadding: ui.du(1); bottomPadding: ui.du(1)
                Label {
                    text: qsTr("Reopen last book")
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                ToggleButton {
                    checked: readerSettings.reopenLastBook
                    onCheckedChanged: {
                        if (page.ready && checked !== readerSettings.reopenLastBook) {
                            debugLog.log("ui", "reopen last book " + checked);
                            readerSettings.setReopenLastBook(checked);
                        }
                    }
                }
            }
            Label {
                text: qsTr("When the app starts, it opens the book you read last instead of the library.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }

            Header { title: qsTr("Library and resources") }
            SettingsRow {
                title: qsTr("Performance profile")
                value: readerSettings.performanceProfile === "eco" ? qsTr("Eco") : qsTr("Balanced")
                onClicked: page.resourceRequested()
            }
            SettingsRow {
                title: qsTr("Storage")
                onClicked: page.storageRequested()
            }

            Header { title: qsTr("Language") }
            RadioGroup {
                id: languageGroup
                Option {
                    text: qsTr("System default")
                    value: "system"
                    selected: languageManager.setting === "system"
                }
                // Language names are shown in their own language (endonyms), so they
                // are intentionally not translated.
                Option {
                    text: "English"
                    value: "en"
                    selected: languageManager.setting === "en"
                }
                Option {
                    text: "Tiếng Việt"
                    value: "vi"
                    selected: languageManager.setting === "vi"
                }
                onSelectedValueChanged: {
                    if (!page.ready || selectedValue === undefined) {
                        return;
                    }
                    debugLog.log("ui", "language setting " + selectedValue);
                    // Rebuilds the scene when the shown language changes (returns to home).
                    languageManager.setSetting(selectedValue);
                }
            }
            Label {
                text: qsTr("Changing the language reloads the app and returns to the library.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }

            Header { title: qsTr("Book details from Open Library") }
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                Label {
                    text: qsTr("Allow lookups")
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                }
                ToggleButton {
                    id: openLibraryToggle
                    checked: metadataLookup.enabled
                    onCheckedChanged: {
                        if (!page.ready || checked === metadataLookup.enabled) {
                            return;
                        }
                        debugLog.log("ui", "open library setting " + checked);
                        metadataLookup.setEnabled(checked);
                    }
                }
            }
            Label {
                text: qsTr("Off by default. When on, the edit page of a book can search openlibrary.org for its details and cover. A request is made only when you start a search, and only the book's title, author and ISBN are sent, over a secure connection. Nothing is changed until you confirm. No account, no tracking.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }

    attachedObjects: [
        // The setting may be refused (no database): show what is stored.
        QtQuick.Connections {
            target: metadataLookup
            onSettingChanged: openLibraryToggle.checked = metadataLookup.enabled
        }
    ]

    onCreationCompleted: {
        page.ready = true;
        debugLog.log("nav", "SettingsPage created, language=" + languageManager.setting
                     + " ui=" + languageManager.uiLanguage);
    }
}

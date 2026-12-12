import bb.cascades 1.3

// "About" entry of the Application menu. Its own file so main.qml does not grow by the icon line.
// The Settings entry keeps the system SettingsActionItem icon.
ActionItem {
    title: qsTr("About")
    imageSource: "asset:///icons/action/info.png"
}

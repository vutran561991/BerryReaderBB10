import bb.cascades 1.3

// Why a book cannot be shown, with "Rebuild content" when rebuilding could help. The owner
// (ReaderPage) binds the fields; the rebuild request goes up as a signal and main.qml leaves the
// reader and starts the rebuild.
Container {
    id: notice
    property string text: ""
    property bool rebuildAvailable: false
    property string bookId: ""
    signal rebuildRequested(string bookId)

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    visible: notice.text.length > 0

    Label {
        text: notice.text
        multiline: true
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.SmallText
    }
    Button {
        text: qsTr("Rebuild content")
        focusPolicy: FocusPolicy.None
        visible: notice.rebuildAvailable && notice.bookId.length > 0
        horizontalAlignment: HorizontalAlignment.Center
        onClicked: notice.rebuildRequested(notice.bookId)
    }
}

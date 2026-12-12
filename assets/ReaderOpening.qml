import bb.cascades 1.3

// Opening state of a book: an ActivityIndicator and a short text, shown only
// while the reading session prepares the book (the first open builds the content, several
// seconds, on the reading worker; never on the UI thread). Back cancels the open through the
// NavigationPane as before. The owner binds `active` to readingSession.preparing.
Container {
    id: opening
    property bool active: false

    horizontalAlignment: HorizontalAlignment.Center
    verticalAlignment: VerticalAlignment.Center
    layout: StackLayout {}
    visible: opening.active

    ActivityIndicator {
        horizontalAlignment: HorizontalAlignment.Center
        preferredWidth: 100
        preferredHeight: 100
        running: opening.active
    }
    Label {
        text: qsTr("Preparing the book...")
        horizontalAlignment: HorizontalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.SmallText
    }
}

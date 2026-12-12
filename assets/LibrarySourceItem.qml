import bb.cascades 1.3

// One row of the "Library folders" list (LibrarySourcesPage): a dark kind icon (folder or book), the
// short name, the full path as a small secondary line and the "volume · status" line. Used for both
// row types; the folder type adds the long-press "Remove from library" menu at the use site. The
// name and the path are untrusted (file and folder names), so they are plain text. Reads ListItem.data
// (kind, name, path, sub, available) and ListItem.view (rowPad, secondary).
CustomListItem {
    id: sourceItem
    dividerVisible: true
    highlightAppearance: HighlightAppearance.Frame
    // Bound copies for the folder row's long-press menu: like the Library rows (LibraryListItem.qml),
    // the menu handler reads these properties instead of the ListItem attached object at trigger time.
    property variant owner: ListItem.view
    property variant folderId: ListItem.data.folderId
    property string folderPath: ListItem.data.path
    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        topPadding: sourceItem.ListItem.view.rowPad; bottomPadding: sourceItem.ListItem.view.rowPad
        ImageView {
            imageSource: sourceItem.ListItem.data.kind === "folder" ? "asset:///icons/folder.png" : "asset:///icons/book.png"
            preferredWidth: ui.du(4)
            preferredHeight: ui.du(4)
            minWidth: ui.du(4)
            minHeight: ui.du(4)
            scalingMethod: ScalingMethod.AspectFit
            verticalAlignment: VerticalAlignment.Center
            rightMargin: ui.du(1.5)
            opacity: sourceItem.ListItem.data.available ? 1.0 : 0.5
        }
        Container {
            layout: StackLayout {}
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            Label {
                text: sourceItem.ListItem.data.name
                textFormat: TextFormat.Plain
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.PrimaryText
                opacity: sourceItem.ListItem.data.available ? 1.0 : 0.5
            }
            Label {
                text: sourceItem.ListItem.data.path
                textFormat: TextFormat.Plain
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: sourceItem.ListItem.view.secondary
                opacity: sourceItem.ListItem.data.available ? 1.0 : 0.5
            }
            Label {
                text: sourceItem.ListItem.data.sub
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: sourceItem.ListItem.view.secondary
            }
        }
    }
}

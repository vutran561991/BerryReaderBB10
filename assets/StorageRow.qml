import bb.cascades 1.3

// One size row of the Storage page: the title on the left and the size on the right (a dash
// while the sizes are not measured yet), then a divider.
Container {
    id: row
    property string title: ""
    property string value: ""
    property bool shown: false

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        horizontalAlignment: HorizontalAlignment.Fill
        topPadding: ui.du(1); bottomPadding: ui.du(1)
        Label {
            text: row.title
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
        }
        Label {
            text: row.shown ? row.value : "-"
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
        }
    }
    Divider {}
}

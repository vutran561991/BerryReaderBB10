import bb.cascades 1.3
import "UiTokens.js" as Tokens

// One row of the Library list view. Root of the "list" ListItemComponent, so
// ListItem.data (the LibraryModel row) and ListItem.view (LibraryPage.libraryList) belong to it.
// Title row: title (stronger: TitleText, at most 2 lines) with the short status ("68%", "New",
// "Queued", "Failed" ...) right-aligned beside it, red when statusAlert; below it the author (1 line)
// and the thin progress bar. The long reason is not drawn here: it stays in the tap message and Book
// details. Line limits come from the native Label (autoSize.maxLineCount). The progress bar
// appears only when the model has a real reading percent (progress >= 0); an unknown percent shows nothing, never a fake 0 %.
// The short status always says the state in words, so colour is never the only signal.
CustomListItem {
    id: row
    dividerVisible: true
    property string bookId: ListItem.data.id
    property string bookTitle: ListItem.data.title
    // Greyed cover for every state but READY.
    property real coverOpacity: ListItem.data.grey ? Tokens.greyOpacity : 1.0
    // The ListView: row sizes and the book actions.
    property variant owner: ListItem.view
    // True when the row has a real reading percent to draw.
    property bool hasProgress: ListItem.data.ready && ListItem.data.progress >= 0
    contextActions: [
        LibraryBookActions {
            owner: row.owner
            bookId: row.bookId
            bookTitle: row.bookTitle
            bookState: row.ListItem.data.display
        }
    ]
    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        leftPadding: row.owner.cellPad * 2; rightPadding: row.owner.cellPad * 2
        topPadding: row.owner.cellPad; bottomPadding: row.owner.cellPad
        Container {
            layout: DockLayout {}
            preferredWidth: row.owner.coverW
            preferredHeight: row.owner.coverH
            verticalAlignment: VerticalAlignment.Center
            ImageView {
                visible: row.ListItem.data.cover.length > 0
                imageSource: row.ListItem.data.cover
                opacity: row.coverOpacity
                preferredWidth: row.owner.coverW
                preferredHeight: row.owner.coverH
                scalingMethod: ScalingMethod.AspectFit
            }
            GeneratedCover {
                visible: row.ListItem.data.cover.length === 0
                title: row.bookTitle
                seed: row.bookId
                compact: true
                preferredWidth: row.owner.coverW
                preferredHeight: row.owner.coverH
                opacity: row.coverOpacity
            }
            // State plate on a greyed cover (smaller than in the grid); the spinner on it runs only
            // on the book being prepared and only while the app is on screen.
            CoverBadge {
                small: true
                display: row.ListItem.data.display
                spinnerActive: row.owner.spinnerActive
            }
        }
        Container {
            layout: StackLayout {}
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            leftMargin: row.owner.cellPad * 2
            verticalAlignment: VerticalAlignment.Center
            // Title row: the title (up to 2 lines) takes the free width, the short status keeps its own
            // content width at the right (capped), so the two never overlap. Failed and Not available are
            // red (colour plus words: the colour is never the only signal). Both texts stay Plain.
            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                horizontalAlignment: HorizontalAlignment.Fill
                Label {
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                    text: row.ListItem.data.title
                    textFormat: TextFormat.Plain
                    multiline: true
                    autoSize.maxLineCount: 2
                    textStyle.base: SystemDefaults.TextStyles.TitleText
                }
                Label {
                    text: row.ListItem.data.shortStatus
                    textFormat: TextFormat.Plain
                    verticalAlignment: VerticalAlignment.Top
                    leftMargin: row.owner.cellPad
                    maxWidth: ui.du(16)
                    multiline: true
                    autoSize.maxLineCount: 1
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.textAlign: TextAlign.Right
                    textStyle.color: Color.create(row.ListItem.data.statusAlert ? Tokens.colorError : Tokens.colorTextSecondary)
                }
            }
            Label {
                text: row.ListItem.data.author
                textFormat: TextFormat.Plain
                visible: row.ListItem.data.author.length > 0
                multiline: true
                autoSize.maxLineCount: 1
                textStyle.base: SystemDefaults.TextStyles.BodyText
                textStyle.color: Color.create(Tokens.colorTextSecondary)
            }
            // Thin progress: the filled part and the rest share the width by their percent. Flat
            // colours, no texture or shadow. Not drawn at all when the percent is unknown.
            Container {
                visible: row.hasProgress
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                horizontalAlignment: HorizontalAlignment.Fill
                preferredHeight: ui.du(Tokens.progressBarHeight)
                maxHeight: ui.du(Tokens.progressBarHeight)
                topMargin: row.owner.cellPad
                background: Color.create(Tokens.colorSeparator)
                Container {
                    visible: row.ListItem.data.progress > 0
                    layoutProperties: StackLayoutProperties { spaceQuota: row.ListItem.data.progress }
                    verticalAlignment: VerticalAlignment.Fill
                    background: Color.create(Tokens.colorAccent)
                }
                Container {
                    visible: row.ListItem.data.progress < 100
                    layoutProperties: StackLayoutProperties { spaceQuota: 100 - row.ListItem.data.progress }
                }
            }
        }
    }
}

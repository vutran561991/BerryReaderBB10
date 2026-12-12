import bb.cascades 1.3
import "UiTokens.js" as Tokens

// One cell of the Library grid. Root of the "grid" ListItemComponent, so
// ListItem.data (the LibraryModel row) and ListItem.view (LibraryPage.libraryList) belong to it.
// The cell has the size the list gives it (computed in LibraryPage, LibraryGridFit.js).
// Inside it the cover area has a fixed size, so one long title never shrinks a cover; the caption
// is the title only, in a box that always holds exactly 2 lines (so one-line and two-line titles
// align) and clips: a longer title ends after line 2 (the SDK has no ellipsis for Label), with the
// line limit done by the native Label (autoSize.maxLineCount), never by cutting characters. The
// full title and any error text stay in Details. A book without a cover shows a generated flat cover of the same footprint; every greyed
// cover gets a state plate (CoverBadge).
CustomListItem {
    id: cell
    dividerVisible: false
    property string bookId: ListItem.data.id
    property string bookTitle: ListItem.data.title
    // Greyed cover for every state but READY (the status text says the state in words as well).
    property real coverOpacity: ListItem.data.grey ? Tokens.greyOpacity : 1.0
    // The ListView: geometry (cell sizes, in pixels) and the book actions.
    property variant owner: ListItem.view
    contextActions: [
        LibraryBookActions {
            owner: cell.owner
            bookId: cell.bookId
            bookTitle: cell.bookTitle
            bookState: cell.ListItem.data.display
        }
    ]
    Container {
        layout: StackLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        leftPadding: cell.owner.cellPad; rightPadding: cell.owner.cellPad
        topPadding: cell.owner.cellPad; bottomPadding: cell.owner.cellPad
        // Cover area: a fixed box; the cover keeps its own aspect inside it (AspectFit).
        Container {
            layout: DockLayout {}
            preferredWidth: cell.owner.coverAreaW
            preferredHeight: cell.owner.coverAreaH
            horizontalAlignment: HorizontalAlignment.Center
            ImageView {
                visible: cell.ListItem.data.cover.length > 0
                imageSource: cell.ListItem.data.cover
                opacity: cell.coverOpacity
                preferredWidth: cell.owner.coverAreaW
                preferredHeight: cell.owner.coverAreaH
                scalingMethod: ScalingMethod.AspectFit
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
            }
            GeneratedCover {
                visible: cell.ListItem.data.cover.length === 0
                title: cell.bookTitle
                author: cell.ListItem.data.author
                seed: cell.bookId
                preferredWidth: cell.owner.placeholderW
                preferredHeight: cell.owner.placeholderH
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                opacity: cell.coverOpacity
            }
            // State plate on every cover that is greyed (not greyed itself); the spinner on it
            // runs only on the book being prepared and only while the app is on screen
            // (owner.spinnerActive), so a recycled item scrolled out of view animates nothing.
            CoverBadge {
                display: cell.ListItem.data.display
                text: cell.ListItem.data.shortStatus
                plateWidth: Math.min(cell.owner.placeholderW * Tokens.badgePlateFraction, cell.owner.coverAreaW)
                spinnerActive: cell.owner.spinnerActive
            }
            // Corner tag (READY only): New, N% or Finished, on the cover footprint, never greyed.
            Container {
                visible: cell.ListItem.data.cornerTag.length > 0
                layout: DockLayout {}
                preferredWidth: cell.owner.placeholderW
                preferredHeight: cell.owner.placeholderH
                horizontalAlignment: HorizontalAlignment.Center
                verticalAlignment: VerticalAlignment.Center
                CoverCornerTag {
                    text: cell.ListItem.data.cornerTag
                    horizontalAlignment: HorizontalAlignment.Right
                    verticalAlignment: VerticalAlignment.Top
                    topMargin: ui.du(Tokens.cornerTagMargin)
                    rightMargin: ui.du(Tokens.cornerTagMargin)
                }
            }
        }
        // Caption: fixed 2-line height, full cell width (so the centred text is centred under the
        // cover). The title (stronger: bold) takes at most 2 lines, top aligned; the box clips, so
        // every cell keeps one size. The state is shown on the cover (plate), not here.
        Container {
            layout: StackLayout {}
            horizontalAlignment: HorizontalAlignment.Fill
            preferredHeight: cell.owner.captionH
            maxHeight: cell.owner.captionH
            clipContentToBounds: true
            Label {
                text: cell.ListItem.data.title
                textFormat: TextFormat.Plain
                multiline: true
                autoSize.maxLineCount: 2
                horizontalAlignment: HorizontalAlignment.Fill
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.fontWeight: FontWeight.Bold
                textStyle.textAlign: TextAlign.Center
            }
        }
    }
}

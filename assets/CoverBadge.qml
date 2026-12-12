import bb.cascades 1.3
import "UiTokens.js" as Tokens

// State plate in the middle of a greyed cover. Grid: a light plate with a mark by state above the
// state text (three dots: queued, not available; the spinner: preparing; pause; a red "!": failed),
// so the colour is never the only signal. List (`small: true`): the small square plate with the mark
// only. A ready book has none. The plate is a sibling of the cover, so it is not greyed with it.
// The spinner runs only while `spinnerActive` (the app is on screen and the page is not covered),
// so a recycled item scrolled out of view animates nothing.
Container {
    id: badge
    // LibraryModel display: "ready", "queued", "processing", "paused", "failed" or "unavailable".
    property string display: "ready"
    property bool spinnerActive: false
    // The smaller, icon-only plate of the list row.
    property bool small: false
    // Grid plate: state text (LibraryModel.shortStatus) and plate width in pixels (cover footprint).
    property string text: ""
    property real plateWidth: 0
    visible: badge.display !== "ready"
    layout: DockLayout {}
    // The small plate is a fixed square; the grid plate has a fixed width and grows with its text.
    preferredWidth: badge.small ? ui.du(Tokens.badgeSizeSmall) : badge.plateWidth
    minHeight: ui.du(badge.small ? Tokens.badgeSizeSmall : Tokens.badgeSize)
    maxHeight: badge.small ? ui.du(Tokens.badgeSizeSmall) : ui.du(100)
    horizontalAlignment: HorizontalAlignment.Center
    verticalAlignment: VerticalAlignment.Center
    background: Color.create(Tokens.colorBadgePlate)
    Container {
        layout: StackLayout {}
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        topPadding: badge.small ? 0 : ui.du(Tokens.badgePlatePadding)
        bottomPadding: badge.small ? 0 : ui.du(Tokens.badgePlatePadding)
        leftPadding: badge.small ? 0 : ui.du(Tokens.badgePlatePadding)
        rightPadding: badge.small ? 0 : ui.du(Tokens.badgePlatePadding)
        ImageView {
            visible: badge.display === "queued" || badge.display === "unavailable"
            imageSource: "asset:///icons/more.png"
            preferredWidth: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            preferredHeight: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            horizontalAlignment: HorizontalAlignment.Center
        }
        ImageView {
            visible: badge.display === "paused"
            imageSource: "asset:///icons/pause.png"
            preferredWidth: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            preferredHeight: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            horizontalAlignment: HorizontalAlignment.Center
        }
        // A symbol, not a word: nothing to translate.
        Label {
            visible: badge.display === "failed"
            text: "!"
            horizontalAlignment: HorizontalAlignment.Center
            textStyle.base: SystemDefaults.TextStyles.TitleText
            textStyle.fontWeight: FontWeight.Bold
            textStyle.color: Color.create(Tokens.colorError)
        }
        ActivityIndicator {
            visible: badge.display === "processing" && badge.spinnerActive
            running: badge.display === "processing" && badge.spinnerActive
            preferredWidth: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            preferredHeight: ui.du(badge.small ? Tokens.badgeIconSizeSmall : Tokens.badgeIconSize)
            horizontalAlignment: HorizontalAlignment.Center
        }
        // State text of the grid plate (the list row says it in its own line). Plain: app text.
        Label {
            visible: !badge.small && badge.text.length > 0
            text: badge.text
            textFormat: TextFormat.Plain
            multiline: true
            horizontalAlignment: HorizontalAlignment.Center
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.fontWeight: FontWeight.Bold
            textStyle.textAlign: TextAlign.Center
            textStyle.color: Color.create(badge.display === "failed" ? Tokens.colorError : Tokens.colorText)
        }
    }
}

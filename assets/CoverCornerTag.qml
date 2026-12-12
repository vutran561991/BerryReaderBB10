import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Small tag in the top-right corner of a READY cover in the Library grid: "New", "N%" or
// "Finished" (the text comes from LibraryModel.cornerTag, translated there). It is a sibling of the
// cover, so it is not greyed with it. Invisible when the text is empty. The text is Plain: it is
// built by the app, but nothing from a book may ever be rich text.
Container {
    id: tag
    // Translated tag text; empty hides the tag.
    property string text: ""
    visible: tag.text.length > 0
    layout: DockLayout {}
    background: Color.create(Tokens.colorBadgePlate)
    leftPadding: ui.du(Tokens.cornerTagPadding)
    rightPadding: ui.du(Tokens.cornerTagPadding)
    topPadding: ui.du(Tokens.cornerTagPadding)
    bottomPadding: ui.du(Tokens.cornerTagPadding)
    Label {
        text: tag.text
        textFormat: TextFormat.Plain
        horizontalAlignment: HorizontalAlignment.Center
        verticalAlignment: VerticalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.SmallText
        textStyle.fontWeight: FontWeight.Bold
        textStyle.color: Color.create(Tokens.colorText)
    }
}

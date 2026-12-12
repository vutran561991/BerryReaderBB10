import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Flat cover for a book without a cover image: one of six colours chosen from
// the book id (stable across restarts), the title in Literata and, outside the compact list size,
// the author. The title and the author are untrusted book text: Plain, never rich text. The owner
// sets the size (preferredWidth/preferredHeight) and the opacity (greyed states).
Container {
    id: cover
    property string title: ""
    property string author: ""
    // The book id; only its characters are used (string arithmetic, no I/O).
    property string seed: ""
    // True in the list row: the author is left out, the cover is small.
    property bool compact: false
    layout: DockLayout {}
    background: Color.create(Tokens.coverColorFor(cover.seed))
    clipContentToBounds: true
    leftPadding: ui.du(1); rightPadding: ui.du(1)
    topPadding: ui.du(1); bottomPadding: ui.du(1)
    Label {
        text: cover.title
        textFormat: TextFormat.Plain
        multiline: true
        autoSize.maxLineCount: cover.compact ? 4 : 3
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Top
        textStyle.base: serif.style
        textStyle.color: Color.create(Tokens.colorCoverTitle)
        textStyle.textAlign: TextAlign.Center
    }
    Label {
        visible: !cover.compact && cover.author.length > 0
        text: cover.author
        textFormat: TextFormat.Plain
        multiline: true
        autoSize.maxLineCount: 1
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Bottom
        textStyle.base: SystemDefaults.TextStyles.SmallText
        textStyle.color: Color.create(Tokens.colorCoverAuthor)
        textStyle.textAlign: TextAlign.Center
    }
    attachedObjects: [
        // Bundled Literata Regular (assets/fonts/literata, OFL) through a FontFaceRule (SDK 10.2+).
        // GUESS: the relative source URL form; a device check confirms that the serif shows.
        // The fallback "serif" is used when the font file cannot be loaded.
        TextStyleDefinition {
            id: serif
            base: SystemDefaults.TextStyles.SmallText
            rules: [
                FontFaceRule {
                    source: "fonts/literata/Literata-Regular.ttf"
                    fontFamily: "Literata"
                }
            ]
            fontFamily: "Literata, serif"
        }
    ]
}

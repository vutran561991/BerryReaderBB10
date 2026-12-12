import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Reader footer: "Chapter n of m" on the left and the whole-book percent on
// the right. The height is fixed (Tokens.footerHeight) whatever the content, so showing or hiding
// the text never changes the size of the render viewport. The percent comes from
// readingSession.bookPermille (core::BookProgress, one function for every percent); it is omitted
// when unknown (-1: the built-in sample, an empty book) and never replaced by a chapter percent.
Container {
    id: footer
    // True for a library book; the built-in sample has no chapters and no book percent.
    property bool bookMode: false
    property int chapterIndex: 0
    property int chapterCount: 0
    // Whole-book position, permille 0..1000; -1 unknown.
    property int bookPermille: -1
    // Paper colours ("#RRGGBB"), bound by ReaderPage to readerSettings.paper*: the same core resolver
    // as the renderer, so the footer matches the page in every paper incl. Custom (no colour maths
    // here). Colour only: the height below stays fixed, a palette change never repaginates.
    property string paperBackground: "#FAFAFA"
    property string paperMuted: "#5F5F5F"

    // One line per palette change: the colours the footer really uses.
    onPaperBackgroundChanged: debugLog.act("footer colours bg=" + footer.paperBackground + " muted=" + footer.paperMuted)
    onPaperMutedChanged: debugLog.act("footer colours bg=" + footer.paperBackground + " muted=" + footer.paperMuted)

    layout: DockLayout {}
    background: Color.create(footer.paperBackground)
    horizontalAlignment: HorizontalAlignment.Fill
    preferredHeight: ui.du(Tokens.footerHeight)
    minHeight: ui.du(Tokens.footerHeight)
    maxHeight: ui.du(Tokens.footerHeight)
    leftPadding: ui.du(Tokens.pagePadding)
    rightPadding: ui.du(Tokens.pagePadding)

    Label {
        text: qsTr("Chapter %1 of %2").arg(footer.chapterIndex + 1).arg(footer.chapterCount)
        visible: footer.bookMode && footer.chapterCount > 1
        horizontalAlignment: HorizontalAlignment.Left
        verticalAlignment: VerticalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.SmallText
        textStyle.color: Color.create(footer.paperMuted)
    }
    Label {
        // Floor, so "100%" only shows at the very end of the book.
        text: Math.floor(footer.bookPermille / 10) + "%"
        visible: footer.bookMode && footer.bookPermille >= 0
        horizontalAlignment: HorizontalAlignment.Right
        verticalAlignment: VerticalAlignment.Center
        textStyle.base: SystemDefaults.TextStyles.SmallText
        textStyle.color: Color.create(footer.paperMuted)
    }
}

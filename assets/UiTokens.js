.pragma library
// Design tokens of the native UI (geometry and visual tokens). Constants only, so this file can be a library: a ".pragma library"
// has no access to context objects, which means it cannot call ui.du() itself.
//
// Use: `import "UiTokens.js" as Tokens` and `leftPadding: ui.du(Tokens.pagePadding)`.
// Sizes are ui.du() units, never physical pixels (no Passport pixel is hard-coded). They are
// composition targets from the kit, not SDK constants: tune them on the device, in this file only.
// Native chrome (title bar, action bar, tabs) keeps its own colours and insets; these colours are
// only for content areas the app draws itself.

/** Side and top padding of a page (kit: 24/720 of the width). */
var pagePadding = 3;
/** Gap between groups of rows. */
var sectionGap = 2;
/** Minimum height of a list row (kit: about 66/720). Target, not an SDK constant. */
var rowHeight = 8;
/** Cover height divided by cover width (book cover, 2:3). Target, not an SDK constant. */
var coverAspect = 1.5;

/** Height of the style sample in the Typography and Paper Sheets (the frame is scaled to fit). */
var previewHeight = 24;

/** Shell colours of the kit (content areas only). */
var colorSurface = "#FAFAFA";
var colorText = "#202020";
var colorTextSecondary = "#686868";
var colorSeparator = "#D6D6D6";
/** Error text (Failed, Not available) in content areas (kit design-tokens.json). */
var colorError = "#A53C32";

/** Fixed height of the reader footer (chapter and book percent); fixed so the page never resizes. */
var footerHeight = 5;

/** Width of a cover in the Library list view (the height follows coverAspect). */
var listCoverWidth = 12;

/** Cover width of the Book details page (kit: about 280/1440 of the width). */
var detailsCoverWidth = 20;

/** Accent and the highlight of the current row (content areas only). */
var colorAccent = "#0092CC";
var colorHighlight = "#E0F0F5";

/** Space above a section heading on a text page (About, Book edit, Lookup preview). */
var sectionBreak = 4;

/** Cover width in the Book edit page (the height follows coverAspect). */
var editCoverWidth = 14;

/** Width of each of the two covers side by side in the Lookup preview (now / Open Library). */
var compareCoverWidth = 11;

/** Height of the caption under a grid cover: the title only, always room for exactly 2 lines (SmallText bold). */
var gridCaptionHeight = 9;

/** Lowest height of a grid cell: below it the grid scrolls instead of shrinking the cover (large system text). */
var gridCellMinHeight = 30;

/** Wide layout (5 or more columns): row height cap as a fraction of the list width (400 / 1440 on the Passport; provisional, the dev will recalculate). */
var gridWideRowFraction = 0.278;

/** Columns from which the grid uses the wide row rule (fewer: about half of the list height per row). */
var gridWideColumns = 5;

/** Opacity of the cover of a book that cannot be opened now (queued, preparing, paused, failed, not available). */
var greyOpacity = 0.4;

/** Height of the thin reading-progress bar in a list row. */
var progressBarHeight = 0.6;

/** Flat cover colours of the generated cover; one is chosen per book. */
var coverPalette = ["#34585E", "#9C7048", "#5F667B", "#766050", "#567061", "#596373"];
/** Title and author colours on a generated cover. */
var colorCoverTitle = "#F8F5E9";
var colorCoverAuthor = "#E2E7DE";

/** Square plate on a greyed cover (library grid, library list) and the mark inside it. */
var badgeSize = 6;
var badgeSizeSmall = 4;
var badgeIconSize = 3.5;
var badgeIconSizeSmall = 2.5;
/** Plate colour (kit): opaque, so the mark is never greyed with the cover. */
var colorBadgePlate = "#F7F7F4";
/** Grid plate: width as a fraction of the cover footprint; the icon sits over the state text. */
var badgePlateFraction = 0.9;
var badgePlatePadding = 1;
/** Corner tag on a cover (top-right), in du. */
var cornerTagPadding = 0.8;
var cornerTagMargin = 0.6;

/**
 * Colour of the generated cover of a book: the sum of the character codes of its id modulo
 * the palette size, so the colour is stable across restarts (string arithmetic only).
 * @param seed the book id (any string; empty gives index 0)
 * @return a colour of coverPalette ("#RRGGBB")
 */
function coverColorFor(seed) {
    var sum = 0;
    var text = String(seed);
    for (var i = 0; i < text.length; i++) {
        sum += text.charCodeAt(i);
    }
    return coverPalette[sum % coverPalette.length];
}

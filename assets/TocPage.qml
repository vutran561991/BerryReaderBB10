import bb.cascades 1.3
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Table of contents of the open book. The entries come from readingSession
// (worker thread, core::buildTocItems): the book's own TOC, or one entry per chapter when it has
// none (TXT, MOBI 6), shown as "Chapter n" when a chapter has no title. The row of the chapter on
// screen is highlighted: the entry last opened here while its chapter is still on screen, else
// the entry whose spine index equals readingSession.chapterIndex (with several entries in one
// chapter, the first; before the first entry, none); the list scrolls to
// it. Each row shows the whole-book percent of the start of its chapter, from the same BookProgress
// as the reader footer (readingSession adds `bookPermille`); it is omitted when unknown. A tap
// opens the entry through the reading session (character anchor) and main.qml closes the page
// (signal `chosen`).
Page {
    id: page
    objectName: "tocPage"
    // Entry last opened from this page while the chapter stayed the same (kept by ReaderPage), or null.
    property variant lastPick: null
    signal chosen()
    // An entry was opened: {index, spineIndex, fragment}.
    signal picked(variant pick)

    // Index of the entry that holds the chapter on screen, or -1. The entry last opened wins when it
    // is still in the chapter on screen: entries sharing one chapter cannot be told apart otherwise.
    function currentIndex(entries) {
        var chapter = readingSession.chapterIndex;
        var pick = page.lastPick;
        if (pick && pick.spineIndex === chapter && pick.index >= 0 && pick.index < entries.length
                && entries[pick.index].spineIndex === pick.spineIndex && entries[pick.index].fragment === pick.fragment) {
            return pick.index;
        }
        var before = -1;
        for (var i = 0; i < entries.length; ++i) {
            if (entries[i].spineIndex === chapter) {
                return i;
            }
            if (entries[i].spineIndex < chapter) {
                before = i;
            }
        }
        return before;
    }

    function fill(entries) {
        tocModel.clear();
        var current = page.currentIndex(entries);
        // Ordinal of the top-level entries only (1, 2, 3 ...); nested entries have none. The spine
        // index is not used: it counts front matter, so it is not the book's chapter number.
        var ordinal = 0;
        for (var i = 0; i < entries.length; ++i) {
            var e = entries[i];
            var number = "";
            if (e.level === 0) {
                ordinal = ordinal + 1;
                number = String(ordinal);
            }
            tocModel.append({
                "title": e.title.length > 0 ? e.title : qsTr("Chapter %1").arg(e.spineIndex + 1),
                "number": number,
                "level": e.level,
                "spineIndex": e.spineIndex,
                "fragment": e.fragment,
                "percent": e.bookPermille >= 0 ? Math.floor(e.bookPermille / 10) + "%" : "",
                "current": i === current
            });
        }
        emptyLabel.visible = entries.length === 0;
        if (current >= 0) {
            tocList.scrollToItem([current], ScrollAnimation.None);
        }
    }

    titleBar: TitleBar { title: qsTr("Contents") }

    Container {
        layout: StackLayout {}
        // A Container with padding (as the rows below), not Label.leftMargin: the margin did not
        // reliably inset this Label in the review of 2026-12-04.
        Container {
            visible: readingSession.title.length > 0
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            Label {
                text: readingSession.title
                textFormat: TextFormat.Plain
                textStyle.base: SystemDefaults.TextStyles.SmallText
                textStyle.color: Color.create(Tokens.colorTextSecondary)
            }
        }
        Label {
            id: emptyLabel
            text: qsTr("This book has no table of contents.")
            visible: false
            multiline: true
            horizontalAlignment: HorizontalAlignment.Center
        }
        ListView {
            id: tocList
            dataModel: tocModel
            // Read by the items through ListItem.view (items cannot see this file's imports).
            property real pad: ui.du(Tokens.pagePadding)
            property real indent: ui.du(Tokens.sectionGap * 1.5)
            property real rowPad: ui.du(1.5)
            property real barWidth: ui.du(0.5)
            property real numberWidth: ui.du(6)
            property variant highlight: Color.create(Tokens.colorHighlight)
            property variant accent: Color.create(Tokens.colorAccent)
            property variant ink: Color.create(Tokens.colorText)
            property variant secondary: Color.create(Tokens.colorTextSecondary)
            onTriggered: {
                var entry = tocModel.data(indexPath);
                debugLog.log("ui", "toc entry " + indexPath[0] + " chapter " + entry.spineIndex);
                debugLog.act("toc open entry=" + indexPath[0] + " chapter=" + entry.spineIndex);
                readingSession.goToTocEntry(entry.spineIndex, entry.fragment);
                // After the jump: a chapter change clears the old pick first (ReaderPage), then this is kept.
                page.picked({ "index": indexPath[0], "spineIndex": entry.spineIndex, "fragment": entry.fragment });
                page.chosen();
            }
            listItemComponents: [
                ListItemComponent {
                    type: ""
                    CustomListItem {
                        id: tocItem
                        dividerVisible: true
                        // Native press/focus highlight of the list (also keyboard navigation and Enter, which
                        // the ListView turns into `triggered`). Frame, not Full: a Full highlight is hidden
                        // by the opaque background of the current row, and the frame stays visible on it, so the
                        // current chapter (background, accent, bold) and the pressed row stay distinct.
                        highlightAppearance: HighlightAppearance.Frame
                        // Outer row: the highlight and the accent bar of the current chapter. The bar keeps
                        // its width (transparent) on the other rows so every title stays aligned. Both
                        // children fill the height, so the highlight leaves no unpainted strip.
                        Container {
                            layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                            background: tocItem.ListItem.data.current ? tocItem.ListItem.view.highlight : Color.Transparent
                            horizontalAlignment: HorizontalAlignment.Fill
                            verticalAlignment: VerticalAlignment.Fill
                            Container {
                                preferredWidth: tocItem.ListItem.view.barWidth
                                verticalAlignment: VerticalAlignment.Fill
                                background: tocItem.ListItem.data.current ? tocItem.ListItem.view.accent : Color.Transparent
                            }
                            Container {
                                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                                layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                                verticalAlignment: VerticalAlignment.Fill
                                leftPadding: tocItem.ListItem.view.pad
                                rightPadding: tocItem.ListItem.view.pad
                                topPadding: tocItem.ListItem.view.rowPad; bottomPadding: tocItem.ListItem.view.rowPad
                                // Number column of the top-level entries (empty for nested ones, same width).
                                Label {
                                    text: tocItem.ListItem.data.number
                                    textFormat: TextFormat.Plain
                                    preferredWidth: tocItem.ListItem.view.numberWidth
                                    verticalAlignment: VerticalAlignment.Center
                                    textStyle.base: SystemDefaults.TextStyles.SmallText
                                    textStyle.color: tocItem.ListItem.data.current ? tocItem.ListItem.view.accent : tocItem.ListItem.view.secondary
                                }
                                // One indentation step per TOC level (at most 8, core::kMaxTocLevel), after the numbers.
                                Container {
                                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                                    verticalAlignment: VerticalAlignment.Center
                                    leftPadding: tocItem.ListItem.data.level * tocItem.ListItem.view.indent
                                    Label {
                                        text: tocItem.ListItem.data.title
                                        textFormat: TextFormat.Plain
                                        multiline: true
                                        textStyle.color: tocItem.ListItem.data.current ? tocItem.ListItem.view.accent : tocItem.ListItem.view.ink
                                        textStyle.fontWeight: tocItem.ListItem.data.current ? FontWeight.Bold : FontWeight.Normal
                                    }
                                }
                                Label {
                                    text: tocItem.ListItem.data.percent
                                    verticalAlignment: VerticalAlignment.Center
                                    textStyle.base: SystemDefaults.TextStyles.SmallText
                                    textStyle.color: tocItem.ListItem.view.secondary
                                }
                            }
                        }
                    }
                }
            ]
        }
    }

    attachedObjects: [
        ArrayDataModel { id: tocModel },
        QtQuick.Connections {
            target: readingSession
            onTocLoaded: page.fill(entries)
        }
    ]

    onCreationCompleted: {
        debugLog.log("nav", "TocPage created");
        debugLog.act("toc open");
        readingSession.requestToc();
    }
}

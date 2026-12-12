import bb.cascades 1.3
// QtQuick types (Connections, Component) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Book details, opened from the long-press menu of the Library. The details are
// read on the library worker (libraryModel.requestDetails, read-only); the page shows the cover,
// title, author, "FORMAT · size · language", the status with the reading percent of the library
// row, and "File location": where the book is (App storage for an old app copy, Device storage or
// SD card for a book used in place; built in LibraryModel as info.locationText) and the original
// file NAME only (no private path is shown). There is no description: the database has no such column,
// so the section is not drawn. Actions: Read (Signature), Edit, and in the overflow Rebuild content
// and Delete; every one goes up as a signal and main.qml does the work (the delete confirmation
// stays on the Library page).
//
// The page has four states (viewState): "loading" (a spinner while the first request or a Retry is
// live), "loaded", "failed" (the database could not be read: message, Retry and Back) and "removed"
// (the book does not exist any more: message and Back). Every request carries a number; an answer
// for another book or another number is ignored, so an old answer never changes the current state.
// The page asks again (refresh()) when the book was edited, when Open Library data was applied and
// when it is the top page again after the reader closed; at most one request is live and one more
// is remembered, so no burst of changes builds a queue.
Page {
    id: page
    objectName: "bookDetailsPage"

    property string bookId: ""
    // "idle", "loading", "loaded", "failed" or "removed".
    property string viewState: "idle"
    property bool loaded: page.viewState === "loaded"
    // Number of the request whose answer counts; requestLive is true until that answer arrived.
    property int requestSeq: 0
    property bool requestLive: false
    // A change arrived while a request was live: ask once more when that answer is in.
    property bool refreshQueued: false
    // The answer of libraryModel.detailsLoaded (keys: see LibraryModel::detailsLoaded).
    property variant info: ({})

    signal readRequested(string bookId)
    signal editRequested(string bookId)
    signal rebuildRequested(string bookId)
    signal deleteRequested(string bookId, string title)
    // Back on the failed and removed states; the owner pops the page.
    signal backRequested()

    // Sends one request; its number is the only one whose answer is accepted.
    function startRequest() {
        page.requestSeq = page.requestSeq + 1;
        page.requestLive = true;
        debugLog.act("details request id=" + page.bookId + " seq=" + page.requestSeq + " state=" + page.viewState);
        libraryModel.requestDetails(page.bookId, page.requestSeq);
    }

    // Starts reading the details of a book; the page shows them when the answer arrives.
    function showBook(id) {
        page.bookId = id;
        page.info = ({});
        page.refreshQueued = false;
        page.viewState = "loading";
        debugLog.act("details open id=" + id);
        page.startRequest();
    }

    // Reads the details again and keeps showing the old ones meanwhile (no spinner). While a request
    // is live the change is remembered and answered by one more request.
    function refresh() {
        if (page.bookId.length === 0 || page.viewState === "idle" || page.viewState === "removed") {
            return;
        }
        debugLog.act("details refresh id=" + page.bookId + " live=" + page.requestLive);
        if (page.requestLive) {
            page.refreshQueued = true;
        } else {
            page.startRequest();
        }
    }

    // "Retry" after a failure: back to the loading state with a new request.
    function retry() {
        debugLog.act("details retry id=" + page.bookId);
        page.refreshQueued = false;
        page.viewState = "loading";
        page.startRequest();
    }

    // The answer of libraryModel.detailsLoaded (keys: see LibraryModel::detailsLoaded).
    function applyAnswer(ok, details) {
        if (details.bookId !== page.bookId || details.requestId !== page.requestSeq) {
            debugLog.act("details drop stale id=" + page.bookId + " seq=" + page.requestSeq + " answerSeq=" + details.requestId
                         + " sameBook=" + (details.bookId === page.bookId));
            return;   // another book or an older request
        }
        page.requestLive = false;
        if (ok) {
            page.info = details;
            page.viewState = "loaded";
        } else {
            page.viewState = details.removed === true ? "removed" : "failed";
        }
        debugLog.act("details state=" + page.viewState + " id=" + page.bookId + " seq=" + page.requestSeq + " ok=" + ok
                     + " queued=" + page.refreshQueued);
        if (page.refreshQueued) {
            page.refreshQueued = false;
            page.refresh();
        }
    }

    // "EPUB · 1.8 MB · en": only the parts that are known.
    function metaLine() {
        var parts = [];
        if (page.info.formatText && page.info.formatText.length > 0) {
            parts.push(page.info.formatText);
        }
        if (page.info.sizeText && page.info.sizeText.length > 0) {
            parts.push(page.info.sizeText);
        }
        if (page.info.language && page.info.language.length > 0) {
            // The native name of the language ("Tiếng Việt") when the code is known, else the code.
            var name = languageManager.languageName(page.info.language);
            parts.push(name.length > 0 ? name : page.info.language);
        }
        return parts.join(" · ");
    }

    // Status line: a READY book shows "Ready · N% read" (or "Ready to read" before the first
    // percent), shown in the accent colour; every other state keeps the library's own status text.
    function statusLine() {
        if (!page.loaded) {
            return "";
        }
        if (page.info.ready === true) {
            return page.info.progress >= 1 ? qsTr("Ready · %1% read").arg(page.info.progress)
                                           : qsTr("Ready to read");
        }
        return page.info.statusText ? page.info.statusText : "";
    }

    titleBar: TitleBar { title: qsTr("Book details") }

    ScrollView {
        scrollViewProperties.scrollMode: ScrollMode.Vertical
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            // First request or Retry: the native spinner is shown only in this state.
            Container {
                layout: StackLayout {}
                visible: page.viewState === "loading"
                horizontalAlignment: HorizontalAlignment.Center
                topMargin: ui.du(Tokens.sectionGap * 2)
                ActivityIndicator {
                    running: page.viewState === "loading"
                    horizontalAlignment: HorizontalAlignment.Center
                }
                Label {
                    text: qsTr("Loading book details...")
                    horizontalAlignment: HorizontalAlignment.Center
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create(Tokens.colorTextSecondary)
                }
            }

            // The database could not be read (Retry) or the book is gone (deleted meanwhile).
            Container {
                layout: StackLayout {}
                visible: page.viewState === "failed" || page.viewState === "removed"
                Label {
                    text: page.viewState === "removed" ? qsTr("This book is no longer in the library.")
                                                       : qsTr("The details of this book could not be read.")
                    multiline: true
                }
                Button {
                    text: qsTr("Retry")
                    visible: page.viewState === "failed"
                    horizontalAlignment: HorizontalAlignment.Fill
                    topMargin: ui.du(Tokens.sectionGap)
                    onClicked: page.retry()
                }
                Button {
                    text: qsTr("Back")
                    horizontalAlignment: HorizontalAlignment.Fill
                    topMargin: ui.du(Tokens.sectionGap)
                    onClicked: {
                        debugLog.act("details back state=" + page.viewState);
                        page.backRequested();
                    }
                }
            }

            Container {
                layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                visible: page.loaded
                Container {
                    layout: DockLayout {}
                    preferredWidth: ui.du(Tokens.detailsCoverWidth)
                    preferredHeight: ui.du(Tokens.detailsCoverWidth * Tokens.coverAspect)
                    verticalAlignment: VerticalAlignment.Top
                    ImageView {
                        imageSource: page.loaded && page.info.cover ? page.info.cover : ""
                        preferredWidth: ui.du(Tokens.detailsCoverWidth)
                        preferredHeight: ui.du(Tokens.detailsCoverWidth * Tokens.coverAspect)
                        scalingMethod: ScalingMethod.AspectFit
                    }
                    // A book without a cover image gets the generated cover (same footprint).
                    GeneratedCover {
                        visible: page.loaded && !(page.info.cover && page.info.cover.length > 0)
                        title: page.loaded ? page.info.title : ""
                        author: page.loaded && page.info.author ? page.info.author : ""
                        seed: page.bookId
                        compact: false
                        preferredWidth: ui.du(Tokens.detailsCoverWidth)
                        preferredHeight: ui.du(Tokens.detailsCoverWidth * Tokens.coverAspect)
                    }
                }
                Container {
                    layout: StackLayout {}
                    layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                    leftMargin: ui.du(Tokens.pagePadding)
                    Label {
                        text: page.loaded ? page.info.title : ""
                        textFormat: TextFormat.Plain
                        multiline: true
                        textStyle.base: titleStyle.style
                    }
                    Label {
                        text: page.loaded ? page.info.author : ""
                        textFormat: TextFormat.Plain
                        visible: page.loaded && page.info.author && page.info.author.length > 0
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SubtitleText
                        textStyle.color: Color.create(Tokens.colorTextSecondary)
                    }
                    Label {
                        text: page.metaLine()
                        visible: page.loaded && text.length > 0
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create(Tokens.colorTextSecondary)
                    }
                    Label {
                        text: page.statusLine()
                        textFormat: TextFormat.Plain
                        visible: page.loaded && text.length > 0
                        multiline: true
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: page.loaded && page.info.ready === true ? Color.create(Tokens.colorAccent)
                                                                                  : Color.create(Tokens.colorText)
                    }
                }
            }

            // Where the book lives: the storage text, then only the original name (no path).
            Container {
                layout: StackLayout {}
                topMargin: ui.du(Tokens.sectionGap * 2)
                visible: page.loaded
                Divider {}
                Container {
                    layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
                    horizontalAlignment: HorizontalAlignment.Fill
                    Label {
                        text: qsTr("File location")
                        verticalAlignment: VerticalAlignment.Center
                        layoutProperties: StackLayoutProperties { spaceQuota: 1 }
                        textStyle.base: SystemDefaults.TextStyles.PrimaryText
                    }
                    Label {
                        text: page.loaded && page.info.locationText ? page.info.locationText : ""
                        visible: text.length > 0
                        verticalAlignment: VerticalAlignment.Center
                        textStyle.base: SystemDefaults.TextStyles.SmallText
                        textStyle.color: Color.create(Tokens.colorTextSecondary)
                    }
                }
                Label {
                    text: page.loaded ? page.info.originalName : ""
                    textFormat: TextFormat.Plain
                    visible: page.loaded && page.info.originalName && page.info.originalName.length > 0
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SmallText
                    textStyle.color: Color.create(Tokens.colorTextSecondary)
                }
            }
        }
    }

    actions: [
        ActionItem {
            title: qsTr("Read")
            imageSource: "asset:///icons/action/next.png"
            enabled: page.loaded && page.info.ready
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                debugLog.act("details read id=" + page.bookId);
                page.readRequested(page.bookId);
            }
        },
        ActionItem {
            title: qsTr("Edit")
            imageSource: "asset:///icons/action/edit.png"
            enabled: page.loaded
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: {
                debugLog.act("details edit id=" + page.bookId);
                page.editRequested(page.bookId);
            }
        },
        ActionItem {
            title: qsTr("Rebuild content")
            imageSource: "asset:///icons/action/refresh.png"
            enabled: page.loaded
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: {
                debugLog.act("details rebuild id=" + page.bookId);
                page.rebuildRequested(page.bookId);
            }
        },
        DeleteActionItem {
            title: qsTr("Delete")
            enabled: page.loaded
            onTriggered: {
                debugLog.act("details delete id=" + page.bookId);
                page.deleteRequested(page.bookId, page.info.title);
            }
        }
    ]

    attachedObjects: [
        // Serif bold title. Literata Bold is bundled (OFL) and loaded through a
        // FontFaceRule (SDK 10.2+), like the generated cover. The rule gets its own family name so it
        // never competes with the Regular face that GeneratedCover registers as "Literata". GUESS: the
        // relative source URL and the bold face of that name (to be checked on a device); "serif" is the
        // fallback when the file cannot be loaded.
        TextStyleDefinition {
            id: titleStyle
            base: SystemDefaults.TextStyles.TitleText
            fontWeight: FontWeight.Bold
            rules: [
                FontFaceRule {
                    source: "fonts/literata/Literata-Bold.ttf"
                    fontFamily: "Literata Bold"
                }
            ]
            fontFamily: "Literata Bold, serif"
        },
        QtQuick.Connections {
            target: libraryModel
            onDetailsLoaded: page.applyAnswer(ok, details)
        },
        // After "Edit": read again, so the page shows the stored values. The details no longer
        // depend on the list, so the order of the list refresh does not matter.
        QtQuick.Connections {
            target: bookEditor
            onBookUpdated: {
                if (bookId === page.bookId) {
                    page.refresh();
                }
            }
        },
        // After "Find on Open Library" was applied.
        QtQuick.Connections {
            target: metadataLookup
            onBookUpdated: {
                if (bookId === page.bookId) {
                    page.refresh();
                }
            }
        }
    ]
}

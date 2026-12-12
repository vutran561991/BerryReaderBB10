import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import "ReaderTouch.js" as ReaderTouch

// The reader (pages are drawn by the native C++ renderer behind readerViewport, in a CPU ImageView
// or a GPU ForeignWindowControl): page/scroll modes, input (inputController performs page moves and
// chapter steps; "chrome on/off" comes back as chromeToggleRequested), contents, style, bookmarks,
// Go to and Search (their pages are opened by main.qml through signals).
//
// Chrome: the native title bar and action bar overlay the page or are hidden; the
// viewport keeps its size, so a tap never repaginates. A fixed-height footer (ReaderFooter) shows
// the chapter and the whole-book percent. On the GPU surface the bars stay native unless the debug
// overlay probe is on (see gpuNativeBar; the probe is a switch on the Developer tools page).
Page {
    id: page
    // main.qml looks for this name (readerOpen): only one reader page may use the bridge.
    objectName: "readerPage"
    property bool paged: readerSettings.paged
    onPagedChanged: {
        // A Settings change while this reader is open below applies at once.
        if (page.created && !page.cleanedUp) {
            debugLog.log("ui", "paged " + page.paged);
            readerViewport.setMode(page.paged);
        }
    }
    // A font preview (Fonts page): the sample in another font, the setting is unchanged.
    property string previewFontId: ""
    // Last position reported by the renderer (pageCount 0: not rendered yet); percent is in the chapter.
    property int pageNo: 0
    property int pageCount: 0
    property int percent: 0
    // Whole-book position, permille (0..1000; -1 unknown): the footer's data source.
    property int bookPermille: readingSession.bookPermille
    // The native chrome (title bar and action bar) is shown as an overlay; false hides it. A tap
    // toggles it (inputController: centre tap, or any tap while the chrome yields).
    property bool chromeShown: true
    // Debug probe: overlay chrome on the GPU surface too. Developer tools builds only: the switch
    // is on the Developer tools page (selfTest.gpuOverlayProbe), read when this page opens and live after.
    property bool gpuOverlayProbe: devToolsEnabled && selfTest.gpuOverlayProbe
    // Decision 10: a GPU page keeps the native bars always visible (normal mode, no tap toggle).
    property bool gpuNativeBar: readerViewport.nativeSurface === "gpu" && !page.gpuOverlayProbe
    // A failure or the opening state needs the chrome (the Back button).
    property bool chromeForced: page.notice.length > 0 || page.unavailable || (page.bookMode && readingSession.preparing)
    property bool chromeOn: page.gpuNativeBar || page.chromeShown || page.chromeForced
    // Touch zones yield while the overlay is on screen: a tap only dismisses it.
    property bool tapYield: !page.gpuNativeBar && page.chromeShown && !page.chromeForced
    // True when a book of the library is shown (reading session), false for the built-in sample.
    property bool bookMode: false
    // Why the book could not be opened (empty when nothing is wrong).
    property string notice: ""
    // False when rebuilding would not change the failure: "Rebuild content" is then not offered.
    property bool canRebuild: true
    // The book file (or its built content) is missing (ReaderUnavailable).
    property bool unavailable: false
    // The library book on screen (empty for the sample); "Rebuild content" needs it.
    property string bookId: ""
    // Last entry opened from the table of contents ({index, spineIndex, fragment}) or null. Several
    // entries can share one chapter, so the TOC highlights this one while the chapter is unchanged.
    property variant tocPick: null
    property bool created: false
    // Idempotent teardown guard; native action menu visibility (menu keys must not turn pages).
    property bool cleanedUp: false
    property bool actionMenuModalHeld: false
    signal screenshotRequested()
    // The user chose to regenerate the content of a book that cannot be opened.
    signal rebuildRequested(string bookId)
    // main.qml opens these over the reader: contents, Typography, Paper, Go to, Search, bookmarks.
    signal tocRequested()
    signal styleRequested()
    signal paperRequested()
    signal gotoRequested()
    signal searchRequested()
    signal bookmarksRequested()
    // Native action menu open/close, for the scene-level modal input guard.
    signal modalStateChanged(bool open)

    // Idempotent teardown invoked after committed pop/navigateTo and on page destruction.
    function cleanup() {
        if (page.cleanedUp) {
            return;
        }
        page.cleanedUp = true;
        if (page.actionMenuModalHeld) {
            page.actionMenuModalHeld = false;
            page.modalStateChanged(false);
        }
        // Saves the reading position and drops the book before the reader is detached.
        readingSession.close();
        if (page.previewFontId.length > 0) {
            readerSettings.endPreview();
        }
        inputController.unregisterReader(page);
        readerViewport.moved.disconnect(page.handleMoved);
        readerViewport.progressChanged.disconnect(page.handleProgress);
        readerViewport.nativeError.disconnect(page.handleNativeError);
        readerViewport.detach();
    }

    // Shows the built-in sample chapter (the position is not saved).
    function showSample() {
        page.bookMode = false;
        page.bookId = "";
        page.notice = "";
        readingSession.close();
        readerViewport.loadSample();
    }
    // Shows the sample chapter in another font without changing the setting (Fonts page).
    function showFontPreview(fontId) {
        page.previewFontId = fontId;
        readerSettings.beginPreview(fontId);
        page.showSample();
    }
    // Opens a library book at its saved position; the reading session saves it from then on.
    function showBook(bookId) {
        page.bookMode = true;
        page.bookId = bookId;
        page.notice = "";
        page.unavailable = false;
        page.canRebuild = true;
        readingSession.openBook(bookId);
    }

    // Shows or hides the overlay chrome. Keys, volume keys and taps go through the C++
    // inputController, which throttles them and captures them only while this page is on top.
    function toggleChrome(source) {
        if (page.gpuNativeBar) {
            debugLog.log("ui", "chrome toggle ignored on the GPU surface (" + source + ")");
            return;
        }
        page.chromeShown = !page.chromeShown;
        debugLog.log("ui", "chrome " + page.chromeShown + " from " + source);
    }
    // A page turned by Space or a volume key hides the chrome (fullscreen); no timer, no state.
    function hideChrome(source) {
        if (page.gpuNativeBar || !page.chromeShown) {
            return;
        }
        page.chromeShown = false;
        debugLog.log("ui", "chrome false from " + source);
    }
    // Gives the keyboard focus back to the key listener's container (a tapped control or a popped
    // page can leave it elsewhere and Space is then lost). Idempotent and cheap.
    function reclaimFocus(reason) {
        debugLog.log("key", "requestFocus from " + reason);
        root.requestFocus();
    }
    function handleProgress(value) {
        page.percent = value;
    }
    function handleMoved(pageIndex, pages, permille, isPaged, edge) {
        page.pageNo = pageIndex;
        page.pageCount = pages;
    }
    // The built-in sample only: a library book's open failure arrives through readingSession.failed
    // with a translated text (readingSession maps the renderer's reason).
    function handleNativeError(reason) {
        if (!page.bookMode) {
            page.notice = reason;
        }
    }

    titleBar: TitleBar {
        title: page.unavailable ? qsTr("Cannot open book")
             : page.bookMode ? readingSession.title
                             : (page.previewFontId.length > 0 ? qsTr("Preview: %1").arg(fontManager.fontName(page.previewFontId))
                                                              : qsTr("Sample"))
        // No title bar over an open book (an Overlay bar is semi-transparent, so it cannot
        // be made opaque). The sample, a font preview and "Cannot open book" keep it as their only
        // context. Overlay is a valid TitleBar ChromeVisibility in Cascades 1.3 (SDK titlebar.h).
        visibility: (page.bookMode && !page.unavailable) ? ChromeVisibility.Hidden
                  : page.gpuNativeBar ? ChromeVisibility.Default
                  : (page.chromeOn ? ChromeVisibility.Overlay : ChromeVisibility.Hidden)
    }
    actionBarVisibility: page.gpuNativeBar ? ChromeVisibility.Default
                                           : (page.chromeOn ? ChromeVisibility.Overlay : ChromeVisibility.Hidden)
    onTapYieldChanged: inputController.setChromeYield(page.tapYield)

    attachedObjects: [
        QtQuick.Connections {
            target: readingSession
            onChapterChanged: page.tocPick = null
            onFailed: {
                page.unavailable = filesMissing;
                page.notice = filesMissing ? "" : reason;
                page.canRebuild = canRebuild;
            }
            // Answer to "Add bookmark": stored, already bookmarked, or why not.
            onBookmarkAdded: {
                debugLog.log("ui", "bookmark added=" + added);
                bookmarkToast.body = message;
                bookmarkToast.show();
            }
        },
        SystemToast { id: bookmarkToast },
        ScreenshotAction { id: screenshotAction; onTriggered: page.screenshotRequested() },
        // A centre tap, a tap while the chrome yields, or an input mapped to "Fullscreen on/off"
        // (controlSettings).
        QtQuick.Connections {
            target: inputController
            onChromeToggleRequested: page.toggleChrome("input")
            onChromeHideRequested: page.hideChrome("key")
            // Captured again means this page is the top page again (after a pushed page closed).
            onCaptureChanged: {
                if (inputController.captured) {
                    page.reclaimFocus("capture");
                }
            }
        },
        // A rotation lays the page out again at the current anchor.
        QtQuick.Connections {
            target: OrientationSupport
            onOrientationChanged: {
                debugLog.log("ui", "orientation " + orientation);
                readerViewport.relayout();
            }
        }
    ]

    Container {
        id: root
        layout: StackLayout {}
        // The page keeps the focus so key events reach the listener below.
        focusPolicy: FocusPolicy.KeyAndTouch
        property real touchDownY: 0
        property real lastTouchY: 0
        property bool scrollDragging: false
        // Where the finger lifted inside the page view (-1: not on it), for taps on links.
        property real pageUpX: -1
        property real pageUpY: -1

        keyListeners: [
            KeyListener {
                onKeyPressed: {
                    debugLog.log("key", "pressed key=" + event.key + " unicode=" + event.unicode
                                 + " shift=" + event.shiftPressed);
                    inputController.keyPressed(event.key, event.shiftPressed);
                }
                onKeyReleased: inputController.keyReleased(event.key)
            }
        ]

        onTouch: ReaderTouch.handle(page, root, event, rootLayout.layoutFrame.width)
        attachedObjects: [
            LayoutUpdateHandler { id: rootLayout }
        ]

        Container {
            id: viewportHost
            layout: DockLayout {}
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            horizontalAlignment: HorizontalAlignment.Fill
            verticalAlignment: VerticalAlignment.Fill
            // Runs before the handler of root (events bubble up). The page views fill this
            // container from its origin, so these are also the pixels of the rendered page.
            onTouch: {
                if (event.isUp()) {
                    root.pageUpX = event.localX;
                    root.pageUpY = event.localY;
                }
            }
            attachedObjects: [
                LayoutUpdateHandler {
                    onLayoutFrameChanged: {
                        readerViewport.setViewportSize(Math.round(layoutFrame.width),
                                                       Math.round(layoutFrame.height));
                    }
                }
            ]
            ImageView {
                id: nativeCpuView
                focusPolicy: FocusPolicy.None
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                scalingMethod: ScalingMethod.None
                visible: readerViewport.nativeSurface === "cpu"
            }
            ForeignWindowControl {
                id: nativeGpuView
                focusPolicy: FocusPolicy.None
                horizontalAlignment: HorizontalAlignment.Fill
                verticalAlignment: VerticalAlignment.Fill
                visible: readerViewport.nativeSurface === "gpu"
            }
            // From the open request until the first page shows.
            ReaderOpening {
                active: page.bookMode && readingSession.preparing
            }
        }
        ReaderUnavailable {
            active: page.unavailable
            bookId: page.bookId
            onOpenAgainRequested: page.showBook(bookId)
            onRebuildRequested: page.rebuildRequested(bookId)
        }
        ReaderNotice {
            text: page.notice
            rebuildAvailable: page.bookMode && page.canRebuild
            bookId: page.bookId
            onRebuildRequested: page.rebuildRequested(bookId)
        }
        // Fixed height, so the viewport above never changes size. The old fallback bar (previous,
        // next, A+, A-) is gone: keys, volume keys and touch zones turn pages (decision 11).
        ReaderFooter {
            bookMode: page.bookMode
            chapterIndex: readingSession.chapterIndex
            chapterCount: readingSession.chapterCount
            bookPermille: page.bookPermille
            paperBackground: readerSettings.paperBackground
            paperMuted: readerSettings.paperMuted
        }
    }

    // Native BB10 reader bar: Contents and Typography on the bar; every other command in the native
    // overflow, which is the quick menu.
    actions: [
        ActionItem {
            title: qsTr("Contents")
            imageSource: "asset:///icons/action/list.png"
            enabled: page.bookMode && readingSession.active
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.tocRequested()
        },
        ActionItem {
            title: qsTr("Typography")
            imageSource: "asset:///icons/action/type.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.styleRequested()
        },
        OverflowAction {
            title: qsTr("Bookmarks")
            imageSource: "asset:///icons/action/bookmark.png"
            enabled: page.bookMode && readingSession.active
            onTriggered: page.bookmarksRequested()
        },
        OverflowAction {
            title: qsTr("Add bookmark")
            imageSource: "asset:///icons/action/bookmark-add.png"
            enabled: page.bookMode && readingSession.active
            onTriggered: readingSession.addBookmark()
        },
        OverflowAction {
            title: qsTr("Paper")
            imageSource: "asset:///icons/action/paper.png"
            onTriggered: page.paperRequested()
        },
        OverflowAction {
            title: qsTr("Go to location")
            imageSource: "asset:///icons/action/goto.png"
            enabled: page.bookMode && readingSession.active
            onTriggered: page.gotoRequested()
        },
        OverflowAction {
            title: qsTr("Search in book")
            imageSource: "asset:///icons/action/search.png"
            enabled: page.bookMode && readingSession.active
            onTriggered: page.searchRequested()
        }
    ]

    onCreationCompleted: {
        inputController.registerReader(page);
        inputController.setChromeYield(page.tapYield);
        if (devToolsEnabled) {
            page.addAction(screenshotAction);
        }
        readerViewport.moved.connect(page.handleMoved);
        readerViewport.progressChanged.connect(page.handleProgress);
        readerViewport.nativeError.connect(page.handleNativeError);
        readerViewport.attachNativeControls(nativeCpuView, nativeGpuView);
        // The mode first, so the first page is built with it; the caller then starts the content
        // (showSample(), showBook() or showFontPreview()).
        readerViewport.setMode(page.paged);
        // No requestFocus() here: the page has no parent until it is pushed, and Cascades then
        // warns "unexpected parent QObject(0x0) ... trigger-signal". The input capture that
        // follows the push calls reclaimFocus("capture").
        page.created = true;
        debugLog.log("reader", "ReaderPage created");
    }
    onActionMenuVisualStateChanged: {
        // Not the signal argument: it is undefined on SDK 10.3.1 (unregistered enum type), which
        // held the input modal forever after the first menu (Space stopped turning pages).
        var open = inputController.isActionMenuOpen(page);
        if (open && !page.actionMenuModalHeld) {
            page.actionMenuModalHeld = true;
            page.modalStateChanged(true);
        } else if (!open && page.actionMenuModalHeld) {
            page.actionMenuModalHeld = false;
            page.modalStateChanged(false);
        }
    }

    QtQuick.Component.onDestruction: page.cleanup()
}

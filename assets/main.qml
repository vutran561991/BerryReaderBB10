import bb.cascades 1.3
import bb.cascades.pickers 1.0
import bb.system 1.2
import berryreader.tools 1.0
// QtQuick types (Connections, the Component attached object) are only available through an
// import; aliased so its ListView and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
// Routing helpers. They hold no state: every function receives `shell`.
import "ReaderRoutes.js" as ReaderRoutes
import "SettingsRoutes.js" as SettingsRoutes
import "SheetRoutes.js" as SheetRoutes
import "ImportRoutes.js" as ImportRoutes
import "SidebarRoutes.js" as SidebarRoutes
import "ShellRoutes.js" as ShellRoutes

// Root BB10 native shell (S2/S3): a TabbedPane whose sidebar tabs filter and sort the one shared
// Library NavigationPane (libraryNav, the only navigation stack) + Application Menu + single-reader
// routing and explicit lifecycle/input ownership. AppShell::createScene() creates an AbstractPane.
// The tabs have no content, so the active pane never changes (SDK: "if the active Tab's content
// is 0 the active pane will not change"); libraryNav is declared as the value of activePane so the
// TabbedPane owns it.
TabbedPane {
    id: shell
    showTabsOnActionBar: false

    // Backend capability gate.
    // The Typography and Paper Sheets use readerSettings.commitStyle / previewStyle / cancelPreview
    // so the style draft transaction exists.
    property bool styleDraftTransactionReady: true
    // Lazily created, reused Sheets: never destroyed inside their own signals.
    property variant typographySheet: null
    property variant paperSheet: null
    property variant goToSheet: null
    // The page whose text field reported focus (Search in book); see pageFieldFocus().
    property variant fieldPage: null
    // SheetRoutes.js: open Sheet, its modal holds, the ONE pending external import.
    property variant openSheet: null
    property int sheetModalCount: 0
    property bool pendingImportActive: false
    property string pendingImportPath: ""

    // Root library page instance created once per scene and pushed onto libraryNav.
    property variant homePage: null
    property bool devToolsWired: false
    // Bounded modal count gating reader input (FilePicker, SystemDialog, native menus, the sidebar).
    property int modalCount: 0
    property bool bookPickerOpen: false
    property bool sidebarModalHeld: false
    // Single-reader transition / reentrancy guards (S3).
    property bool readerPushPending: false
    property bool readerClosingForSwitch: false
    property bool pendingReaderActive: false
    property string pendingReaderBookId: ""
    // A ReaderPage was created and its cleanup() (session close + viewport detach) has not run yet.
    // Stays true while the page is popping, so a new reader is never created before the old one
    // released the single readingSession/readerViewport. Independent of whether Cascades
    // already removed the page from the shell during the pop transition.
    property bool readerLive: false
    // The live ReaderPage left, or is leaving, the shell (Back, pop, navigateTo); cleared when
    // the transition ended and the page was cleaned up.
    property bool readerPopPending: false

    // Handles of the objects below for the routing helpers (*.js): they reach main.qml objects
    // through the shell instead of by id.
    // libraryNav is the one navigation stack; kept as `nav` so the routing helpers stay stable.
    property alias nav: libraryNav
    property alias picker: bookPicker
    property alias defReader: readerPage
    property alias defEdit: editPage
    property alias defLookup: lookupPage
    property alias defSettings: settingsPage
    property alias defAbout: aboutPage
    property alias defControls: controlsPage
    property alias defToc: tocPage
    property alias defBookmarks: bookmarksPage
    property alias defFonts: fontsPage
    property alias defTypographySheet: typographySheetDef
    property alias defPaperSheet: paperSheetDef
    property alias defGoToSheet: goToSheetDef
    property alias defSearch: searchPage
    property alias defDetails: detailsPage
    property alias defFolderBrowser: folderBrowserPage
    property alias defSources: sourcesPage
    property alias defStorage: storagePage
    property alias defResourceUse: resourceUsePage
    property alias pendingTimer: pendingImportTimer
    property alias allTab: tabAll
    property alias readyTab: tabReady
    property alias processingTab: tabProcessing
    property alias unavailableTab: tabUnavailable
    property alias sortTab: tabSort
    property alias sortDialog: sortDialogItem

    // The single navigation stack (libraryNav); the routing helpers ask for it by this name.
    function activeStack() {
        return libraryNav;
    }

    // No spinner animates while the Library is hidden: a page covers it.
    function syncHomeCovered() {
        if (shell.homePage) {
            shell.homePage.covered = libraryNav.top !== shell.homePage;
        }
    }

    // Reports the top page to InputController; a non-reader top clears reader capture without
    // destroying ReaderPage.
    function syncEffectiveTop() {
        var topPage = libraryNav.top ? libraryNav.top : null;
        inputController.setTopPage(topPage);
    }

    // Puts the sidebar highlight on the tab of the current filter (a Sort press or a dialog answer
    // must not leave it on the Sort tab). Setting activeTab to a content-less tab keeps activePane.
    function syncSidebar() {
        SidebarRoutes.syncActiveTab(shell);
    }

    function setModalActive(open) {
        if (open) {
            shell.modalCount = shell.modalCount + 1;
        } else if (shell.modalCount > 0) {
            shell.modalCount = shell.modalCount - 1;
        }
        inputController.dialogOpen = shell.modalCount > 0;
    }

    function setFieldFocused(focused) {
        inputController.fieldFocused = focused;
    }

    // A page with a text field reports its focus here; the page is remembered so that leaving it
    // (the top page changes) clears the flag even if the field never reported losing focus, or
    // reader capture (Space paging) would stay off.
    function pageFieldFocus(page, focused) {
        if (focused) {
            shell.fieldPage = page;
        } else if (shell.fieldPage === page) {
            shell.fieldPage = null;
        }
        shell.setFieldFocused(focused);
    }

    // Shown whenever a second import/rebuild/edit is refused. The only qsTr copy of this text, so
    // the routing helpers (which carry no translatable text) call it through the shell.
    function busyText() {
        return qsTr("Another import or rebuild is still running. Wait for it to finish.");
    }

    function pendingReplacedText() { return qsTr("A newer file replaced the one waiting to be imported."); }
    function toastNotice(text) { noticeToast.body = text; noticeToast.show(); }
    function sheetBlocking() { return SheetRoutes.sheetBlocking(shell); }
    function deferImport(path) { SheetRoutes.deferImport(shell, path); }

    function takeScreenshot() {
        debugLog.log("screenshot", "requested");
        // Delay so the action menu has closed before the window is captured
        // (same approach as BlackBerry's appshot sample).
        shotTimer.start();
    }

    // Entry points that pages connect to (signals cannot pass `shell`); the logic is in *Routes.js.
    function openStyle() { SheetRoutes.openStyle(shell); }
    function openPaper() { SheetRoutes.openPaper(shell); }
    function openGoTo() { SheetRoutes.openGoTo(shell); }
    function openFonts() { ReaderRoutes.openFonts(shell); }
    function showHome() { ReaderRoutes.showHome(shell); }
    function openBookPicker() { ImportRoutes.openBookPicker(shell); }
    function openFolderBrowser() { ImportRoutes.openFolderBrowser(shell); }
    function openSources() { ImportRoutes.openSources(shell); }
    function startImport(path) { ImportRoutes.startImport(shell, path); }
    function rebuildBook(bookId) { ImportRoutes.rebuildBook(shell, bookId); }
    function resetFromEdit(bookId) { ImportRoutes.resetFromEdit(shell, bookId); }
    function rebuildFromReader(bookId) { ImportRoutes.rebuildFromReader(shell, bookId); }

    // Application menu (native swipe down from top edge).
    Menu.definition: MenuDefinition {
        settingsAction: SettingsActionItem {
            onTriggered: SettingsRoutes.openSettings(shell)
        }
        actions: [
            AboutAction {
                onTriggered: SettingsRoutes.openAbout(shell)
            }
        ]
    }

    // The Library stack. Declared as the value of activePane (not inside a Tab); see the header.
    activePane: NavigationPane {
        id: libraryNav
        onTopChanged: {
            // The reader left the stack (system Back, pop, navigateTo): block new readers until
            // its transition ended and cleanup() ran.
            if (shell.readerLive && !shell.readerPushPending && !ReaderRoutes.readerInStack(shell)) {
                shell.readerPopPending = true;
            }
            // Left a page whose field had the focus: the flag must not outlive it. Not cleared
            // while that page is still the top page.
            if (shell.fieldPage && libraryNav.top !== shell.fieldPage) {
                shell.fieldPage = null;
                shell.setFieldFocused(false);
            }
            shell.syncHomeCovered();
            shell.syncEffectiveTop();
        }
        onPushTransitionEnded: {
            shell.readerPushPending = false;
        }
        onPopTransitionEnded: {
            debugLog.log("nav", "libraryNav pop page");
            // Reading changes the "recently read" order and progress shown in the library.
            libraryModel.refresh();
            ReaderRoutes.destroyPoppedPage(page);
            ReaderRoutes.finishReaderSwitchIfPending(shell);
            // Details is the top page again after the reader (or the edit page) closed.
            ReaderRoutes.refreshTopDetails(shell);
        }
        onNavigateToTransitionEnded: {
            debugLog.log("nav", "libraryNav navigateTo ended count=" + pages.length);
            libraryModel.refresh();
            for (var i = 0; i < pages.length; ++i) {
                ReaderRoutes.destroyPoppedPage(pages[i]);
            }
            ReaderRoutes.finishReaderSwitchIfPending(shell);
        }
    }

    // Sidebar tabs (no content): four filters of the Library list and the Sort tab, which opens a
    // native dialog. Icons are interim existing ones.
    Tab {
        id: tabAll
        title: qsTr("All books")
        imageSource: "asset:///icons/action/book.png"
        onTriggered: SidebarRoutes.filterTabTriggered(shell, "all")
    }
    Tab {
        id: tabReady
        title: qsTr("Ready")
        imageSource: "asset:///icons/action/check.png"
        onTriggered: SidebarRoutes.filterTabTriggered(shell, "ready")
    }
    Tab {
        id: tabProcessing
        title: qsTr("Processing")
        imageSource: "asset:///icons/action/refresh.png"
        onTriggered: SidebarRoutes.filterTabTriggered(shell, "processing")
    }
    Tab {
        id: tabUnavailable
        title: qsTr("Not available")
        imageSource: "asset:///icons/action/info.png"
        onTriggered: SidebarRoutes.filterTabTriggered(shell, "unavailable")
    }
    Tab {
        id: tabSort
        title: qsTr("Sort: %1").arg(sortDialogItem.labelFor(libraryModel.sort))
        imageSource: "asset:///icons/action/list.png"
        onTriggered: SidebarRoutes.sortTabTriggered(shell)
    }

    // The sidebar (swipe from the left / bottom-left button) holds the modal count while visible,
    // so reader input stays off. Reads the property: the SDK documents the signal argument as
    // unreadable from QML (undefined), which never released the modal count.
    onSidebarVisualStateChanged: ShellRoutes.sidebarVisible(shell, shell.sidebarVisualState !== SidebarVisualState.Hidden)

    attachedObjects: [
        // Single owner for the book FilePicker across the scene.
        FilePicker {
            id: bookPicker
            type: FileType.Other
            title: qsTr("Choose a book")
            filter: ["*.epub", "*.txt", "*.mobi", "*.prc", "*.azw3"]
            onPickerOpened: {
                debugLog.act("import picker opened");
                if (!shell.bookPickerOpen) {
                    shell.bookPickerOpen = true;
                    shell.setModalActive(true);
                }
            }
            onPickerClosed: {
                debugLog.act("import picker closed");
                ShellRoutes.releaseBookPicker(shell);
            }
            // Defensive: canceled comes before pickerClosed; the release is idempotent.
            onCanceled: {
                debugLog.act("import picker canceled");
                ShellRoutes.releaseBookPicker(shell);
            }
            onFileSelected: {
                debugLog.log("import", "picked a file");
                shell.startImport(selectedFiles[0]);
            }
        },
        ComponentDefinition { id: libraryPageDef; source: "LibraryPage.qml" },
        ComponentDefinition { id: readerPage; source: "ReaderPage.qml" },
        ComponentDefinition { id: settingsPage; source: "SettingsPage.qml" },
        ComponentDefinition { id: aboutPage; source: "AboutPage.qml" },
        ComponentDefinition { id: editPage; source: "BookEditPage.qml" },
        ComponentDefinition { id: lookupPage; source: "LookupPage.qml" },
        ComponentDefinition { id: tocPage; source: "TocPage.qml" },
        ComponentDefinition { id: bookmarksPage; source: "BookmarksPage.qml" },
        ComponentDefinition { id: typographySheetDef; source: "TypographySheet.qml" },
        ComponentDefinition { id: paperSheetDef; source: "PaperSheet.qml" },
        ComponentDefinition { id: goToSheetDef; source: "GoToSheet.qml" },
        ComponentDefinition { id: searchPage; source: "SearchPage.qml" },
        ComponentDefinition { id: detailsPage; source: "BookDetailsPage.qml" },
        ComponentDefinition { id: storagePage; source: "StoragePage.qml" },
        ComponentDefinition { id: folderBrowserPage; source: "FolderBrowserPage.qml" },
        ComponentDefinition { id: sourcesPage; source: "LibrarySourcesPage.qml" },
        ComponentDefinition { id: resourceUsePage; source: "ResourceUsePage.qml" },
        ComponentDefinition { id: fontsPage; source: "FontsPage.qml" },
        ComponentDefinition { id: controlsPage; source: "ControlsPage.qml" },
        // Sort choice opened by the Sort tab; holds the modal count while shown.
        LibrarySortDialog {
            id: sortDialogItem
            onModalChanged: shell.setModalActive(open)
            onAnswered: shell.syncSidebar()
        },
        QtQuick.Connections {
            target: libraryModel
            // Keep the sidebar highlight on the current filter, whoever changed it.
            onFilterChanged: shell.syncSidebar()
            onViewChanged: {
                if (shell.homePage) {
                    shell.homePage.applyLayout();
                }
            }
            onDeleteFinished: {
                if (shell.homePage) {
                    shell.homePage.showStatus(ok ? qsTr("The book was deleted.")
                        : (bookOpen ? qsTr("The book is open in the reader. Close the book first, then delete it.")
                                    : qsTr("The book could not be deleted.")));
                }
            }
        },
        // "Reopen last book": asked once per app run (readerSettings remembers it, so a rebuilt
        // scene after a language change does not reopen a book); the answer opens the reader.
        QtQuick.Connections {
            target: readingSession
            onLastBookFound: {
                if (bookId.length > 0) {
                    ReaderRoutes.openReader(shell, bookId);
                }
            }
            onGoToFailed: shell.toastNotice(message)   // one toast for Go to and Search jumps
        },
        QtQuick.Connections {
            target: bookEditor
            onBookUpdated: libraryModel.refresh()
        },
        QtQuick.Connections {
            target: metadataLookup
            onBookUpdated: libraryModel.refresh()
        },
        QtQuick.Connections {
            target: libraryQueue
            // Coalesced by the queue (about twice a second at most): books were added, removed or changed.
            onLibraryChanged: libraryModel.refresh()
            // No notice on add: the book shows greyed in the list and the import row ran.
            onAdded: ShellRoutes.queueStatus(shell, "added id=" + bookId, "")
            // A scan that finished looked at the folders: books may have appeared or vanished (SD card).
            onScanningChanged: if (!libraryQueue.scanning) libraryModel.recheckAvailability()
            onQueued: ShellRoutes.queueStatus(shell, "queued id=" + bookId, qsTr("The book was added to the queue."))
            onRebuilt: ShellRoutes.queueStatus(shell, "details reset id=" + bookId, qsTr("The book was reset to its own details."))
            onDuplicateFound: ShellRoutes.duplicateFound(shell, existingBookId, title)
            onFailed: ShellRoutes.queueStatus(shell, "failed", reason)
            onCancelled: ShellRoutes.queueStatus(shell, "cancelled", qsTr("Cancelled."))
        },
        SystemToast { id: noticeToast },
        // Runs the pending import after the Sheet's closed handler returned.
        QTimer {
            id: pendingImportTimer
            interval: 50
            singleShot: true
            onTimeout: SheetRoutes.runPending(shell)
        },
        Screenshot { id: screenshot },
        QTimer {
            id: shotTimer
            interval: 400
            singleShot: true
            onTimeout: {
                var url = debugLog.nextScreenshotUrl();
                var result = screenshot.captureWindow(url, Application.mainWindow.handle);
                debugLog.reportScreenshot(result);
            }
        }
    ]

    onCreationCompleted: {
        ReaderRoutes.wireHomePage(shell, libraryPageDef.createObject());
        shell.syncEffectiveTop();
        shell.syncSidebar();
        if (readerSettings.takeReopenRequest()) {
            readingSession.findLastBook();
        }
        debugLog.log("nav", "main.qml created");
    }

    QtQuick.Component.onDestruction: ShellRoutes.resetOnDestruction(shell)
}

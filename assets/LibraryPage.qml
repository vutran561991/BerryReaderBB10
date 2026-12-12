import bb.cascades 1.3
import bb.system 1.2
// QtQuick types (Connections) are only available through an import; aliased so its ListView
// and other names never clash with bb.cascades. Use QtQuick.X.
import QtQuick 1.0 as QtQuick
import berryreader.tools 1.0
import "UiTokens.js" as Tokens
import "LibraryGridFit.js" as GridFit

// Library root page (extracted in S1 from main.qml).
// Owns the virtualised book ListView (grid/list) and the delete confirmation dialog; the header
// (banners, search) is LibraryHeader.qml; the filter and sort live in the TabbedPane sidebar (main.qml). Does not reference scene-level
// NavigationPane IDs or own FilePicker/Importer; communicates intents through signals
// wired by main.qml. Native action bar with Search, the Signature "Add"
// (asks "Choose folder" or "Choose book") and the grid / list toggle; long press
// offers Details, Edit, Rebuild (READY), Retry (FAILED) and Delete. A tap opens a READY
// book, explains any other state, and asks "delete?" for a book whose file is not available.
Page {
    id: page
    objectName: "libraryPage"

    // Status banner text set by scene-level import/rebuild/delete/invoke outcomes.
    property string statusText: ""
    // Book that an import found already in the library (offered through "Open existing book").
    property string duplicateId: ""
    // True while another page covers this one (set by main.qml): no spinner animates under it.
    property bool covered: false
    // Contextual search bar visibility toggled by the native Search action.
    property bool searchOpen: false
    // Grid columns for the measured list width (set by fitGrid(); the core default until then).
    property int gridColumns: libraryModel.columns

    signal chooseFolderRequested()
    signal chooseBookRequested()
    signal sourcesRequested()
    signal openBookRequested(string bookId)
    signal detailsRequested(string bookId)
    signal editBookRequested(string bookId)
    signal rebuildBookRequested(string bookId)
    signal screenshotRequested()
    signal devToolsRequested()
    signal modalStateChanged(bool open)
    signal fieldFocusChanged(bool focused)

    function applyLayout() {
        libraryList.applyLayout();
    }

    // Computes the grid from the measured list: columns from the list width (core
    // libraryGridColumns), row height from the cover plus a 2-line caption (LibraryGridFit.js, never
    // below Tokens.gridCellMinHeight). cellAspectRatio = cell width / height. The list frame does not
    // depend on the cell size, so this cannot loop; a change under 0.005 is ignored.
    function fitGrid() {
        var listW = listFrame.layoutFrame.width;
        var h = listFrame.layoutFrame.height;
        var w = listW - 2 * ui.du(Tokens.pagePadding);
        if (w <= 0 || h <= 0) {
            return;
        }
        var cols = libraryModel.columnsForWidth(Math.round(listW));
        var fit = GridFit.fitGrid(listW, h, cols, gridLayout.horizontalCellSpacing, gridLayout.verticalCellSpacing,
                                  libraryList.cellPad, libraryList.captionH, ui.du(Tokens.gridCellMinHeight),
                                  ui.du(Tokens.pagePadding), Tokens.coverAspect, Tokens.gridWideRowFraction,
                                  Tokens.gridWideColumns);
        var cellW = fit.cellW;
        var cellH = fit.cellH;
        if (cellW <= 0) {
            return;
        }
        var ratio = cellW / cellH;
        if (cols !== page.gridColumns || Math.abs(ratio - gridLayout.cellAspectRatio) > 0.005 || libraryList.cellW === 0) {
            page.gridColumns = cols;
            gridLayout.cellAspectRatio = ratio;
            libraryList.cellW = cellW;
            libraryList.cellH = cellH;
            // Numbers only, one line per change of the computed cell.
            debugLog.act("lib grid list=" + Math.round(w) + "x" + Math.round(h) + " cell=" + cellW + "x" + cellH
                         + " ratio=" + ratio.toFixed(3) + " cols=" + cols + " rule=" + (fit.wide ? "wide" : "narrow")
                         + " rows=" + (h / (cellH + gridLayout.verticalCellSpacing)).toFixed(2) + " items=" + libraryModel.count);
        }
    }

    function toggleSearch() {
        debugLog.act("lib search toggle wasOpen=" + (page.searchOpen || libraryModel.searching));
        if (page.searchOpen || libraryModel.searching) {
            page.searchOpen = false;
            libHeader.clearSearch();
        } else {
            page.searchOpen = true;
            libHeader.focusSearch();
        }
    }

    // Every path that opens the reader goes through here: the search field must give up focus
    // first, or inputController.fieldFocused stays true and reader capture (Space paging) stays off.
    function requestOpenBook(bookId) {
        libHeader.loseFocus();
        debugLog.act("lib open " + (bookId.length > 0 ? "id=" + bookId : "sample"));
        page.openBookRequested(bookId);
    }

    // Asks before deleting a book (also called by the Book details page through main.qml).
    function requestDelete(bookId, title) {
        libraryList.confirmDelete(bookId, title, false);
    }

    // The "Add" action: asks which kind of source to add.
    function showImportChooser() {
        importDialog.ask();
    }

    function clearNotices() {
        page.duplicateId = "";
        page.statusText = "";
    }

    function showStatus(text) {
        page.statusText = text;
    }

    function showDuplicate(bookId, title) {
        page.duplicateId = bookId;
        page.statusText = qsTr("This book is already in your library: %1")
            .arg(title.length > 0 ? title : qsTr("(untitled)"));
    }

    titleBar: TitleBar { title: qsTr("Library") }

    // The library page: the header (banners, search) over the virtualised book list, which takes the
    // rest of the screen and scrolls by itself (no ScrollView around it).
    Container {
        layout: StackLayout {}
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill

        LibraryHeader {
            id: libHeader
            statusText: page.statusText
            duplicateId: page.duplicateId
            searchOpen: page.searchOpen
            spinnerActive: libraryQueue.foreground && !page.covered
            onOpenExistingRequested: page.requestOpenBook(page.duplicateId)
            onNoticeDismissed: page.clearNotices()
            onFieldFocusChanged: page.fieldFocusChanged(focused)
        }

        // Virtualised: the ListView creates items for the visible rows only, and each item's
        // ImageView loads its own thumbnail, so covers load lazily. The data model is C++
        // (LibraryModel; its queries run on a worker thread).
        ListView {
            id: libraryList
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            visible: libraryModel.count > 0
            dataModel: libraryModel
            // Sizes for the rows (read by the items through ListItem.view), in du units.
            property real cellPad: ui.du(1)
            // Page margin on both sides in the grid only (fitGrid() subtracts it; list rows have their own).
            leftPadding: libraryModel.gridView ? ui.du(Tokens.pagePadding) : 0
            rightPadding: libraryModel.gridView ? ui.du(Tokens.pagePadding) : 0
            // Spinners run only while the app is on screen and this page is not covered.
            property bool spinnerActive: libraryQueue.foreground && !page.covered
            property real coverW: ui.du(Tokens.listCoverWidth)
            property real coverH: ui.du(Tokens.listCoverWidth * Tokens.coverAspect)

            // Grid geometry in pixels, set by page.fitGrid() from the laid-out size of this
            // list: a cell, its cover area (a fixed box), the cover placeholder (cover aspect) and
            // the caption. 0 until the first measurement.
            property real cellW: 0
            property real cellH: 0
            property real captionH: ui.du(Tokens.gridCaptionHeight)
            property real coverAreaW: Math.max(0, libraryList.cellW - 2 * libraryList.cellPad)
            property real coverAreaH: Math.max(0, libraryList.cellH - 2 * libraryList.cellPad - libraryList.captionH)
            property real placeholderW: Math.min(libraryList.coverAreaW, libraryList.coverAreaH / Tokens.coverAspect)
            property real placeholderH: libraryList.placeholderW * Tokens.coverAspect

            // Grid or list layout, following the stored choice (the model also switches its
            // item type, "grid" or "list").
            function applyLayout() {
                libraryList.layout = libraryModel.gridView ? gridLayout : listLayout;
            }
            function rebuildBook(bookId) {
                debugLog.act("lib rebuild id=" + bookId);
                page.rebuildBookRequested(bookId);
            }
            function retryBook(bookId) {
                debugLog.act("lib retry id=" + bookId);
                page.clearNotices();
                libraryQueue.retryBook(bookId);
            }
            function editBook(bookId) {
                debugLog.act("lib edit id=" + bookId);
                page.editBookRequested(bookId);
            }
            function showDetails(bookId) {
                libHeader.loseFocus();
                debugLog.act("lib details id=" + bookId);
                page.detailsRequested(bookId);
            }
            // Asks before deleting; nothing is removed until the dialog is confirmed. `missing` is
            // true for a book whose file is not available (Yes removes what the app keeps,
            // No keeps everything); otherwise the book file in the folder is deleted too.
            function confirmDelete(bookId, title, missing) {
                debugLog.act("lib delete ask id=" + bookId + " missing=" + missing + " busy=" + libraryQueue.busy);
                if (libraryQueue.busy) {
                    page.statusText = qsTr("Another import or rebuild is still running. Wait for it to finish.");
                    return;
                }
                deleteDialog.ask(bookId, title, missing);
            }

            // A tap opens a READY book; a book that is not available asks "delete?"; any other
            // book says why it cannot be opened yet.
            onTriggered: {
                var book = libraryModel.data(indexPath);
                page.duplicateId = "";
                debugLog.act("lib tap id=" + book.id + " display=" + book.display);
                if (book.tap === "open") {
                    page.statusText = "";
                    page.requestOpenBook(book.id);
                } else if (book.tap === "askDelete") {
                    libraryList.confirmDelete(book.id, book.title, true);
                } else {
                    page.statusText = book.tapText;
                }
            }

            attachedObjects: [
                // The first measurement is applied at once; later changes (a notice appears, the
                // system text size changes) are coalesced by one single-shot timer.
                LayoutUpdateHandler {
                    id: listFrame
                    onLayoutFrameChanged: {
                        if (libraryList.cellW === 0) {
                            page.fitGrid();
                        } else {
                            // Qt 4.8 QTimer has no restart(); start() restarts a running timer.
                            fitTimer.start();
                        }
                    }
                },
                QTimer {
                    id: fitTimer
                    interval: 120
                    singleShot: true
                    onTimeout: page.fitGrid()
                }
            ]

            listItemComponents: [
                ListItemComponent {
                    type: "grid"
                    LibraryGridItem {}
                },
                ListItemComponent {
                    type: "list"
                    LibraryListItem {}
                }
            ]
        }
    }

    // Native BB10 action bar: Search / Import book (Signature, at most one per page) / View toggle,
    // with secondary and dev-only actions in native overflow. Settings/About live in Application Menu.
    actions: [
        ActionItem {
            title: qsTr("Search")
            imageSource: "asset:///icons/action/search.png"
            enabled: libraryModel.count > 0 || libraryModel.searching || page.searchOpen
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.toggleSearch()
        },
        ActionItem {
            title: qsTr("Add")
            imageSource: "asset:///icons/action/plus.png"
            enabled: !libraryQueue.busy
            ActionBar.placement: ActionBarPlacement.Signature
            onTriggered: {
                debugLog.act("lib add");
                page.showImportChooser();
            }
        },
        LibraryViewAction {},
        LibraryFoldersAction {
            onFoldersRequested: page.sourcesRequested()
        },
        LibraryRefreshAction {
            onNoticeCleared: page.clearNotices() // a stale notice must not hide the Stop/Pause rows
        },
        LibraryPauseAction {
            onNoticeCleared: page.clearNotices()
        }
    ]

    onCreationCompleted: {
        if (devToolsEnabled) {
            perfProbe.markOnce("app_start_to_home"); // the probe exists in debug builds only
        }
        libraryList.applyLayout();
        libraryModel.refresh();
        // ActionItem has no 'visible' property (it is not a Control): the debug-only action
        // is created unattached and added to the page only when developer tools exist.
        if (devToolsEnabled) {
            page.addAction(openSampleAction);
            page.addAction(screenshotAction);
            page.addAction(devToolsAction);
        }
    }

    attachedObjects: [
        ActionItem {
            id: openSampleAction
            title: qsTr("Open sample")
            imageSource: "asset:///icons/action/book.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: page.requestOpenBook("")
        },
        ScreenshotAction {
            id: screenshotAction
            onTriggered: {
                debugLog.act("lib screenshot");
                page.screenshotRequested();
            }
        },
        ActionItem {
            id: devToolsAction
            title: qsTr("Developer tools")
            imageSource: "asset:///icons/action/settings.png"
            ActionBar.placement: ActionBarPlacement.InOverflow
            onTriggered: page.devToolsRequested()
        },
        GridListLayout {
            id: gridLayout
            columnCount: page.gridColumns
            // Set by fitGrid() from the measured list; 1.0 (the SDK default) until the first one.
            horizontalCellSpacing: ui.du(1)
            verticalCellSpacing: ui.du(1)
        },
        StackListLayout { id: listLayout },
        // Asks before a book is deleted (see libraryList.confirmDelete).
        LibraryDeleteDialog {
            id: deleteDialog
            onModalChanged: page.modalStateChanged(open)
            onConfirmed: {
                if (missing) {
                    libraryModel.deleteMissingBook(bookId);
                } else {
                    libraryModel.deleteBookWithFile(bookId);
                }
            }
        },
        // "Add": the two ways to put books in the library.
        LibraryAddDialog {
            id: importDialog
            onModalChanged: page.modalStateChanged(open)
            onChooseFolder: page.chooseFolderRequested()
            onChooseBook: page.chooseBookRequested()
        }
    ]

    QtQuick.Component.onDestruction: {
        deleteDialog.release();
        importDialog.release();
        page.fieldFocusChanged(false);
    }
}

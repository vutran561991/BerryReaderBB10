// Reader navigation and page-opening helpers of the root shell (main.qml). Split out of main.qml;
// behaviour is unchanged.
//
// Every function takes the root shell (`shell`, the TabbedPane; its stack is `shell.nav` = libraryNav) as its first argument and keeps its state in
// shell properties (readerLive, readerPopPending, ...): the scene is rebuilt on a language change,
// so this file must hold no state and no QObject of its own, and it is deliberately not a
// ".pragma library" (it needs the context objects readingSession, debugLog, libraryQueue, ...).
// Objects declared in main.qml are reached through shell aliases (nav, def*), never by id.
// No translatable text lives here: qsTr stays in QML files so the translation contexts hold.

/** Page with `objectName` inside `stack`, or null. */
function findPage(stack, name) {
    if (!stack) {
        return null;
    }
    for (var i = 0; i < stack.count(); ++i) {
        var p = stack.at(i);
        if (p && p.objectName === name) {
            return p;
        }
    }
    return null;
}

/** True when a ReaderPage is currently in the library NavigationPane. */
function readerInStack(shell) {
    return findPage(shell.nav, "readerPage") !== null;
}

/** True when a reader page exists or is leaving: only one readerViewport exists. */
function readerOpen(shell) {
    return readerInStack(shell) || shell.readerLive;
}

/** Creates and pushes the single ReaderPage. Precondition: no ReaderPage is in the stack. */
function pushNewReader(shell, bookId) {
    var page = shell.defReader.createObject();
    page.screenshotRequested.connect(shell.takeScreenshot);
    page.rebuildRequested.connect(shell.rebuildFromReader);
    page.tocRequested.connect(function () { openToc(shell); });
    page.bookmarksRequested.connect(function () { openBookmarks(shell); });
    page.styleRequested.connect(shell.openStyle);
    page.paperRequested.connect(shell.openPaper);
    page.gotoRequested.connect(shell.openGoTo);
    page.searchRequested.connect(function () { openSearch(shell); });
    page.modalStateChanged.connect(shell.setModalActive);
    shell.readerPushPending = true;
    shell.readerLive = true;
    shell.readerPopPending = false;
    debugLog.log("nav", "push ReaderPage");
    debugLog.act("reader push " + (bookId.length > 0 ? "id=" + bookId : "sample"));
    // Numbers only: a non-zero count here means a modal guard leaked and reader input is off.
    debugLog.act("reader push modals=" + shell.modalCount + " sidebarHeld=" + shell.sidebarModalHeld
                 + " pickerOpen=" + shell.bookPickerOpen + " field=" + inputController.fieldFocused);
    shell.nav.push(page);
    if (bookId.length > 0) {
        page.showBook(bookId);
    } else {
        page.showSample();
    }
}

/**
 * Single entry point for opening any book or the sample chapter (S3).
 * - Same book already open: focus/return to the existing ReaderPage without reopening.
 * - Different book (or font preview open): close, pop and detach the existing ReaderPage first,
 *   then open the new book after the pop/navigateTo transition completed.
 * - Guards against double taps and reentrancy.
 */
function openReader(shell, bookId) {
    var nav = shell.nav;
    // The previous reader is still popping (it may already be gone from the stack, or not):
    // queue the request; finishReaderSwitchIfPending() pushes it once cleanup() ran.
    if (shell.readerPopPending || (shell.readerLive && !readerInStack(shell))) {
        shell.pendingReaderBookId = bookId;
        shell.pendingReaderActive = true;
        return;
    }
    var existing = findPage(nav, "readerPage");
    if (existing) {
        var isPreview = existing.previewFontId && existing.previewFontId.length > 0;
        var sameBook = !isPreview && ((bookId.length > 0 && existing.bookMode && existing.bookId === bookId)
                                      || (bookId.length === 0 && !existing.bookMode));
        if (sameBook && !shell.readerClosingForSwitch) {
            shell.pendingReaderActive = false;
            debugLog.act("reader reopen same book");
            if (nav.top !== existing) {
                nav.navigateTo(existing);
            }
            existing.reclaimFocus("return");
            return;
        }
        // Different book or replacing a font preview: wait for clean close/detach first.
        debugLog.act("reader switch queued");
        shell.pendingReaderBookId = bookId;
        shell.pendingReaderActive = true;
        if (!shell.readerClosingForSwitch) {
            shell.readerClosingForSwitch = true;
            readingSession.close();
            if (shell.homePage && nav.count() > 1) {
                shell.readerPopPending = true;
                nav.navigateTo(shell.homePage);
            }
        }
        return;
    }
    if (shell.readerPushPending || shell.readerLive) {
        return;
    }
    pushNewReader(shell, bookId);
}

/** Navigates back to the library root across any stack depth (NavigationPane::navigateTo). */
function showHome(shell) {
    shell.pendingReaderActive = false;
    shell.readerClosingForSwitch = false;
    if (shell.bookPickerOpen) {
        shell.picker.close();
    }
    if (shell.homePage && shell.nav.count() > 1) {
        readingSession.close();
        if (readerInStack(shell)) {
            shell.readerPopPending = true;
        }
        shell.nav.navigateTo(shell.homePage);
    }
}

/**
 * Asks the Book details page to read again when it is the top page of the library stack. Called at
 * the end of a pop transition (the reader or the edit page closed above it); the page coalesces the
 * request, and nothing is asked while the details page is below another page.
 */
function refreshTopDetails(shell) {
    var top = shell.nav ? shell.nav.top : null;
    if (top && top.objectName === "bookDetailsPage") {
        top.refresh();
    }
}

/** Pops the Library NavigationPane's top page (never the root page). */
function closeTop(shell) {
    var stack = shell.activeStack();
    if (stack && stack.count() > 1) {
        if (stack === shell.nav && stack.top && stack.top.objectName === "readerPage") {
            shell.readerPopPending = true;
        }
        stack.pop();
    }
}

/**
 * Finishes ReaderPage save/close/unregister/detach synchronously before the page is destroyed, so
 * a queued book switch can never race with the old page's onDestruction.
 */
function destroyPoppedPage(page) {
    if (!page) {
        return;
    }
    if (page.objectName === "readerPage") {
        page.cleanup();
    }
    // The Developer tools page is owned and reused by C++; never destroy it here.
    if (!page.devToolsPage) {
        page.destroy();
    }
}

/**
 * Called at the end of every pop/navigateTo transition, after destroyPoppedPage() ran cleanup().
 * The page argument of the signals can be 0 (page already deleted; its onDestruction already ran
 * cleanup()), so the state is derived from the final stack instead.
 */
function settleReaderPop(shell) {
    if (readerInStack(shell)) {
        return;
    }
    shell.readerLive = false;
    shell.readerPopPending = false;
}

/** Pushes the queued reader once the previous one is fully gone. */
function finishReaderSwitchIfPending(shell) {
    settleReaderPop(shell);
    if (!shell.pendingReaderActive) {
        return;
    }
    if (readerOpen(shell) || shell.readerPopPending) {
        return;
    }
    var nextId = shell.pendingReaderBookId;
    shell.pendingReaderActive = false;
    shell.pendingReaderBookId = "";
    shell.readerClosingForSwitch = false;
    pushNewReader(shell, nextId);
}

/** Connects the signals of the library root page and registers it as the shell's home page. */
function wireHomePage(shell, page) {
    page.chooseBookRequested.connect(shell.openBookPicker);
    page.chooseFolderRequested.connect(shell.openFolderBrowser);
    page.sourcesRequested.connect(shell.openSources);
    page.openBookRequested.connect(function (bookId) { openReader(shell, bookId); });
    page.detailsRequested.connect(function (bookId) { openDetails(shell, bookId); });
    page.editBookRequested.connect(function (bookId) { openEdit(shell, bookId); });
    page.rebuildBookRequested.connect(shell.rebuildBook);
    page.screenshotRequested.connect(shell.takeScreenshot);
    page.devToolsRequested.connect(function () { openDevTools(shell); });
    page.modalStateChanged.connect(shell.setModalActive);
    // Keyed on the page: a page pushed over the library clears a stale field focus flag.
    page.fieldFocusChanged.connect(function (focused) { shell.pageFieldFocus(page, focused); });
    shell.homePage = page;
    shell.nav.push(page);
}

/**
 * Pushes the Book details page over the library; one at a time. Read opens the reader
 * on top of it (Back returns here), Edit opens the edit page; Rebuild and Delete leave to the
 * library first because their progress and confirmation are shown there.
 */
function openDetails(shell, bookId) {
    var nav = shell.nav;
    if (nav.top && nav.top.objectName === "bookDetailsPage") {
        return;
    }
    var page = shell.defDetails.createObject();
    page.readRequested.connect(function (id) { openReader(shell, id); });
    page.editRequested.connect(function (id) { openEdit(shell, id); });
    page.rebuildRequested.connect(shell.rebuildFromReader);
    page.backRequested.connect(function () { closeTop(shell); });
    page.deleteRequested.connect(function (id, title) {
        shell.showHome();
        if (shell.homePage) {
            shell.homePage.requestDelete(id, title);
        }
    });
    debugLog.log("nav", "push BookDetailsPage");
    debugLog.act("nav push details");
    nav.push(page);
    page.showBook(bookId);
}

function openEdit(shell, bookId) {
    if (libraryQueue.busy) {
        if (shell.homePage) {
            shell.homePage.statusText = shell.busyText();
        }
        return;
    }
    var nav = shell.nav;
    if (nav.top && nav.top.objectName === "bookEditPage" && nav.top.bookId === bookId) {
        return;
    }
    var page = shell.defEdit.createObject();
    page.resetRequested.connect(shell.resetFromEdit);
    page.lookupRequested.connect(function (id) { openLookup(shell, id); });
    page.modalStateChanged.connect(shell.setModalActive);
    page.fieldFocusChanged.connect(function (focused) { shell.pageFieldFocus(page, focused); });
    debugLog.log("nav", "push BookEditPage");
    nav.push(page);
    page.showBook(bookId);
}

function openLookup(shell, bookId) {
    if (!metadataLookup.enabled || libraryQueue.busy) {
        return;
    }
    var stack = shell.activeStack();
    if (stack.top && stack.top.objectName === "lookupPage") {
        return;
    }
    var page = shell.defLookup.createObject();
    page.done.connect(function () { closeTop(shell); });
    page.modalStateChanged.connect(shell.setModalActive);
    debugLog.log("nav", "push LookupPage");
    stack.push(page);
    page.start(bookId);
}

function openToc(shell) {
    var nav = shell.nav;
    if (nav.top && nav.top.objectName === "tocPage") {
        return;
    }
    var page = shell.defToc.createObject();
    // The reader keeps the last entry opened here; the page reads it and reports a new one.
    var reader = findPage(nav, "readerPage");
    if (reader) {
        page.lastPick = reader.tocPick;
        page.picked.connect(function (pick) { reader.tocPick = pick; });
    }
    page.chosen.connect(function () { closeTop(shell); });
    debugLog.act("reader contents");
    debugLog.log("nav", "push TocPage");
    nav.push(page);
}

/** Pushes the Search in book page over the reader (one at a time). */
function openSearch(shell) {
    var nav = shell.nav;
    if (nav.top && nav.top.objectName === "searchPage") {
        return;
    }
    var page = shell.defSearch.createObject();
    page.chosen.connect(function () { closeTop(shell); });
    // Keyed on the page, so main.qml can clear a stale focus flag when the page leaves.
    page.fieldFocusChanged.connect(function (focused) { shell.pageFieldFocus(page, focused); });
    debugLog.act("reader search page");
    debugLog.log("nav", "push SearchPage");
    nav.push(page);
    page.focusField();
}

function openBookmarks(shell) {
    var nav = shell.nav;
    if (nav.top && nav.top.objectName === "bookmarksPage") {
        return;
    }
    var page = shell.defBookmarks.createObject();
    page.chosen.connect(function () { closeTop(shell); });
    debugLog.act("reader bookmarks page");
    debugLog.log("nav", "push BookmarksPage");
    nav.push(page);
}

function openFonts(shell) {
    var stack = shell.activeStack();
    if (stack.top && stack.top.objectName === "fontsPage") {
        return;
    }
    var page = shell.defFonts.createObject();
    page.previewAllowed = !readerOpen(shell);
    page.previewRequested.connect(function (fontId) { openFontPreview(shell, fontId); });
    page.modalStateChanged.connect(shell.setModalActive);
    debugLog.log("nav", "push FontsPage");
    stack.push(page);
}

/** Font preview uses the single native viewport on the library stack; blocked while a reader is open. */
function openFontPreview(shell, fontId) {
    if (readerOpen(shell) || shell.readerPopPending || shell.readerPushPending || shell.pendingReaderActive) {
        return;
    }
    var page = shell.defReader.createObject();
    page.screenshotRequested.connect(shell.takeScreenshot);
    page.styleRequested.connect(shell.openStyle);
    page.paperRequested.connect(shell.openPaper);
    page.modalStateChanged.connect(shell.setModalActive);
    shell.readerPushPending = true;
    shell.readerLive = true;
    shell.readerPopPending = false;
    debugLog.log("nav", "push font preview " + fontId);
    shell.nav.push(page);
    page.showFontPreview(fontId);
}

/** Developer tools (debug builds only). */
function openDevTools(shell) {
    if (!devToolsEnabled) {
        return;
    }
    var stack = shell.activeStack();
    var page = selfTest.createPage();
    if (!page) {
        debugLog.log("nav", "DevToolsPage failed to load");
        return;
    }
    if (stack.indexOf(page) >= 0) {
        if (stack.top !== page) {
            stack.navigateTo(page);
        }
        return;
    }
    if (!shell.devToolsWired) {
        page.screenshotRequested.connect(shell.takeScreenshot);
        shell.devToolsWired = true;
    }
    debugLog.log("nav", "push DevToolsPage");
    stack.push(page);
}

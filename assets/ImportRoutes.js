// Import / rebuild / reset flows of the root shell (main.qml). Split out of main.qml.
// "Choose book" (single FilePicker, added in place), "Choose folder"
// (the in-app folder browser page) and the Library folders page; nothing here copies a book.
// Same rules as ReaderRoutes.js: the shell (the root TabbedPane; its stack is libraryNav) is the first argument and owns all state;
// no ".pragma library"; no translatable text (the refusal text comes from shell.busyText());
// objects of main.qml are reached through shell aliases.

/** Opens the book FilePicker ("Choose book") unless an import or rebuild is still running. */
function openBookPicker(shell) {
    debugLog.act("import picker busy=" + libraryQueue.busy);
    if (libraryQueue.busy) {
        if (shell.homePage) {
            shell.homePage.showStatus(shell.busyText());
        }
        return;
    }
    shell.picker.open();
}

/** Page with `objectName` in the library stack, or null. */
function findInNav(shell, name) {
    var stack = shell.nav;
    for (var i = 0; i < stack.count(); ++i) {
        var p = stack.at(i);
        if (p && p.objectName === name) {
            return p;
        }
    }
    return null;
}

/** "Choose folder": pushes the in-app folder browser (folders only) unless one command is running. */
function openFolderBrowser(shell) {
    debugLog.act("import folder browser busy=" + libraryQueue.busy);
    if (libraryQueue.busy) {
        if (shell.homePage) {
            shell.homePage.showStatus(shell.busyText());
        }
        return;
    }
    if (findInNav(shell, "folderBrowserPage")) {
        return;
    }
    var page = shell.defFolderBrowser.createObject();
    page.chosen.connect(function (path) { chooseFolder(shell, path); });
    debugLog.log("nav", "push FolderBrowserPage");
    shell.nav.push(page);
}

/**
 * The folder chosen in the browser: the browser closes and the library adds the folder (the path is
 * validated again there) and scans it. The page under it (Library or Library folders) shows the result.
 */
function chooseFolder(shell, path) {
    debugLog.act("import folder chosen pathLen=" + (path ? path.length : -1));
    var browser = findInNav(shell, "folderBrowserPage");
    if (browser && shell.nav.top === browser) {
        shell.nav.pop();
    }
    var started = libraryQueue.addFolder(path);
    if (shell.homePage) {
        shell.homePage.duplicateId = "";
        // A started add shows the import row (LibraryStatusBanner), not a sticky notice.
        shell.homePage.statusText = started ? "" : shell.busyText();
    }
}

/** Pushes the "Library folders" page over the library; one at a time. */
function openSources(shell) {
    debugLog.act("nav push sources");
    if (findInNav(shell, "librarySourcesPage")) {
        return;
    }
    var page = shell.defSources.createObject();
    page.addFolderRequested.connect(function () { openFolderBrowser(shell); });
    page.modalStateChanged.connect(shell.setModalActive);
    debugLog.log("nav", "push LibrarySourcesPage");
    shell.nav.push(page);
}

/** Clears the library notice after `started`, or shows the refusal text when the importer was busy. */
function noticeAfterStart(shell, started) {
    if (started) {
        if (shell.homePage) {
            shell.homePage.statusText = "";
        }
    } else if (shell.homePage) {
        shell.homePage.statusText = shell.busyText();
    }
}

/**
 * Adds a book file chosen in the picker, in place (the file stays where it is; its folder is not
 * added). One operation runs at a time. While a Sheet is open the request is parked in the single
 * pending slot (SheetRoutes.js) and runs after it.
 */
function startImport(shell, path) {
    debugLog.act("import start blocked=" + shell.sheetBlocking() + " busy=" + libraryQueue.busy + " pathLen=" + (path ? path.length : -1));
    if (shell.sheetBlocking()) {
        shell.deferImport(path);
        return;
    }
    shell.showHome();
    if (shell.homePage) {
        shell.homePage.duplicateId = "";
    }
    noticeAfterStart(shell, libraryQueue.importFile(path));
}

/** Regenerates content/ of a stored book from its original. Closes readingSession first. */
function rebuildBook(shell, bookId) {
    debugLog.act("import rebuild id=" + bookId + " busy=" + libraryQueue.busy);
    readingSession.close();
    if (shell.homePage) {
        shell.homePage.duplicateId = "";
    }
    noticeAfterStart(shell, libraryQueue.rebuildBook(bookId));
}

/** Resets a book to its own embedded details (from the edit page). */
function resetFromEdit(shell, bookId) {
    shell.showHome();
    if (shell.homePage) {
        shell.homePage.duplicateId = "";
    }
    noticeAfterStart(shell, libraryQueue.resetBook(bookId));
}

/** Rebuild requested from the reader page: leave the reader first. */
function rebuildFromReader(shell, bookId) {
    shell.showHome();
    rebuildBook(shell, bookId);
}

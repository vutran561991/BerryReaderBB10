// Event handlers of the root shell (main.qml) that were moved out to keep the file small. Same
// rules as SidebarRoutes.js: the shell is the first argument and owns all state; no ".pragma
// library" (the functions need the context objects debugLog and inputController); no translatable
// text (qsTr stays in main.qml and is passed in).

/** Logs `logText` under "import" and shows `text` on the Library page, when there is one. */
function queueStatus(shell, logText, text) {
    debugLog.log("import", logText);
    if (shell.homePage && text) {
        shell.homePage.showStatus(text);
    }
}

/** A queue duplicate notice: the Library page offers to open the existing book. */
function duplicateFound(shell, existingBookId, title) {
    debugLog.log("import", "duplicate of id=" + existingBookId);
    if (shell.homePage) {
        shell.homePage.showDuplicate(existingBookId, title);
    }
}

/** The sidebar holds the modal count while visible, so reader input stays off. */
function sidebarVisible(shell, visible) {
    if (visible && !shell.sidebarModalHeld) {
        shell.sidebarModalHeld = true;
        shell.setModalActive(true);
    } else if (!visible && shell.sidebarModalHeld) {
        shell.sidebarModalHeld = false;
        shell.setModalActive(false);
    }
}

/** Releases the modal count held by the book picker, once, whichever of its signals comes first. */
function releaseBookPicker(shell) {
    if (shell.bookPickerOpen) {
        shell.bookPickerOpen = false;
        shell.setModalActive(false);
    }
}

/** Clears every shell guard and the input state when the scene is destroyed (language change). */
function resetOnDestruction(shell) {
    shell.pendingReaderActive = false;
    shell.readerClosingForSwitch = false;
    shell.readerPushPending = false;
    shell.readerLive = false;
    shell.readerPopPending = false;
    shell.modalCount = 0;
    shell.openSheet = null;
    shell.sheetModalCount = 0;
    shell.pendingImportActive = false;
    shell.bookPickerOpen = false;
    shell.sidebarModalHeld = false;
    shell.sortDialog.release();
    inputController.setTopPage(null);
    inputController.dialogOpen = false;
    inputController.fieldFocused = false;
}

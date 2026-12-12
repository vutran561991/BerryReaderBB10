// Reading-style Sheet routes of the root shell (main.qml). Same rules as ReaderRoutes.js: the
// shell (the root TabbedPane; its stack is libraryNav) is the first argument and owns all state; no ".pragma library"; no
// translatable text; objects of main.qml are reached through shell aliases.
//
// Entry points: the reader's "Typography" bar action and the overflow (quick menu) action "Paper",
// and the Settings buttons "Typography" and "Paper".
//
// Pending import: an external import that arrives while a Sheet is open is not started under
// the modal. ImportRoutes.startImport asks sheetBlocking() and parks the path in ONE slot (a newer
// request replaces the older one and says so in a toast). The slot runs once, from a single-shot
// timer, after the Sheet's closed() signal (SDK 10.3.1 AbstractDialog::closed(): emitted when the
// dialog is completely closed, after the close animation) and after every nested modal of the Sheet
// (Fonts picker, remove dialog) was released. It is never run inside the closed handler itself.
// Cancel and Apply are the same here: the draft is dropped or committed by the Sheet, never by this.

/** Opens the Typography Sheet (draft, preview and one Apply; see TypographySheet.qml). */
function openStyle(shell) {
    if (!shell.styleDraftTransactionReady) {
        return;
    }
    // Created once and reused: destroying a Sheet from its own closed() signal is unsafe in
    // Cascades 1.3 (the object is still inside its close transition), so it is never destroyed
    // here. Its modal hold is released by its own onClosed handler.
    if (!shell.typographySheet) {
        shell.typographySheet = shell.defTypographySheet.createObject();
        wireSheet(shell, shell.typographySheet);
    }
    debugLog.act("sheet open typography pending=" + shell.pendingImportActive);
    shell.openSheet = shell.typographySheet;
    shell.typographySheet.openWithDraft();
}

/** Opens the Go to location Sheet (slider over the whole book; see GoToSheet.qml). */
function openGoTo(shell) {
    if (!shell.goToSheet) {
        shell.goToSheet = shell.defGoToSheet.createObject();
        wireSheet(shell, shell.goToSheet);
    }
    debugLog.act("sheet open goto pending=" + shell.pendingImportActive);
    shell.openSheet = shell.goToSheet;
    shell.goToSheet.openAtCurrent();
}

/** Opens the Paper Sheet (same contract as the Typography Sheet). */
function openPaper(shell) {
    if (!shell.styleDraftTransactionReady) {
        return;
    }
    if (!shell.paperSheet) {
        shell.paperSheet = shell.defPaperSheet.createObject();
        wireSheet(shell, shell.paperSheet);
    }
    debugLog.act("sheet open paper pending=" + shell.pendingImportActive);
    shell.openSheet = shell.paperSheet;
    shell.paperSheet.openWithDraft();
}

/** Connects a new Sheet once: input hold, nested-modal count and the closed() signal. */
function wireSheet(shell, sheet) {
    sheet.modalStateChanged.connect(shell.setModalActive);
    sheet.modalStateChanged.connect(function (open) {
        // Mirrors the Sheet's own hold and those of its nested pages (balanced by their flags).
        if (open) {
            shell.sheetModalCount = shell.sheetModalCount + 1;
        } else {
            if (shell.sheetModalCount > 0) {
                shell.sheetModalCount = shell.sheetModalCount - 1;
            }
            schedulePending(shell);
        }
    });
    sheet.closed.connect(function () {
        debugLog.act("sheet closed modals=" + shell.sheetModalCount + " pending=" + shell.pendingImportActive);
        if (shell.openSheet === sheet) {
            shell.openSheet = null;
        }
        schedulePending(shell);
    });
}

/** True while a Sheet is open or opening, or one of its nested pickers/dialogs is still held. */
function sheetBlocking(shell) {
    // Truthiness, not "!== null": a QtQuick 1 `variant` property set to null reads back as
    // undefined, so a strict null test was always true and parked every import (device log
    // 2026-12-03: "import start blocked=true ... modals=0" with no Sheet open).
    return (shell.openSheet ? true : false) || shell.sheetModalCount > 0;
}

/** Parks an import path in the single pending slot; a newer path replaces (and announces) the old one. */
function deferImport(shell, path) {
    // Numbers only: the path is private.
    debugLog.act("import deferred replaced=" + shell.pendingImportActive + " modals=" + shell.sheetModalCount);
    if (shell.pendingImportActive) {
        shell.toastNotice(shell.pendingReplacedText());
    }
    shell.pendingImportPath = path;
    shell.pendingImportActive = true;
}

/** Starts the single-shot timer that runs the slot once nothing blocks (never inside a signal handler). */
function schedulePending(shell) {
    if (shell.pendingImportActive && !sheetBlocking(shell)) {
        debugLog.act("import pending scheduled");
        shell.pendingTimer.start();
    }
}

/** Timer slot: runs the pending import once. A busy importer drops it with a visible toast, never queues. */
function runPending(shell) {
    if (!shell.pendingImportActive || sheetBlocking(shell)) {
        return;
    }
    var path = shell.pendingImportPath;
    shell.pendingImportActive = false;
    shell.pendingImportPath = "";
    if (libraryQueue.busy) {
        debugLog.act("import pending dropped busy");
        shell.toastNotice(shell.busyText());
        return;
    }
    debugLog.act("import pending run");
    shell.startImport(path);
}

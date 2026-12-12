// Sidebar (TabbedPane tabs) handlers of the root shell (main.qml): the four filter tabs and the
// Sort tab. Same rules as ReaderRoutes.js: the shell is the first argument and owns all state; no
// ".pragma library" (the functions need the context objects libraryModel and debugLog); no
// translatable text (the tab titles and the dialog texts stay in QML files).
// The tabs have no content, so a tab never changes the page: the filter applies where the user is.

/** True while a reader push, pop or deferred open is in flight: the tab press is ignored then. */
function transitionBusy(shell) {
    return shell.readerPopPending || shell.readerPushPending || shell.pendingReaderActive;
}

/** The filter tab of a core filter name ("all", "ready", "processing", "unavailable"), or null. */
function filterTab(shell, name) {
    if (name === "ready") {
        return shell.readyTab;
    }
    if (name === "processing") {
        return shell.processingTab;
    }
    if (name === "unavailable") {
        return shell.unavailableTab;
    }
    if (name === "all") {
        return shell.allTab;
    }
    return null;
}

/** Highlights the tab of the current filter (a Sort tab press must not keep the highlight). */
function syncActiveTab(shell) {
    var tab = filterTab(shell, libraryModel.filter);
    if (tab && shell.activeTab !== tab) {
        shell.activeTab = tab;
    }
}

/**
 * A filter tab was triggered: applies `name` through the model (the query runs on the worker
 * thread). Idempotent, because setting activeTab from code may trigger the tab again (unverified).
 */
function filterTabTriggered(shell, name) {
    if (transitionBusy(shell)) {
        debugLog.log("nav", "sidebar filter ignored: reader transition");
    } else if (libraryModel.filter !== name) {
        debugLog.act("lib filter to=" + name);
        libraryModel.setFilter(name);
    }
    shell.syncSidebar();
}

/** The Sort tab was triggered: opens the sort dialog (the answer ends in syncSidebar()). */
function sortTabTriggered(shell) {
    if (transitionBusy(shell)) {
        debugLog.log("nav", "sidebar sort ignored: reader transition");
        shell.syncSidebar();
        return;
    }
    shell.sortDialog.ask(libraryModel.sort);
}

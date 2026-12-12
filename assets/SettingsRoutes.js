// Settings-group page routes of the root shell (main.qml): Settings, About, Storage, Resource use
// and Controls. Split out of ReaderRoutes.js to keep that file under the size limit; same rules:
// the shell (the root TabbedPane; its stack is libraryNav) is the first argument and owns all state; no ".pragma library"; no
// translatable text; objects of main.qml are reached through shell aliases.

/** Page with `objectName` inside `stack`, or null (same as ReaderRoutes.findPage; no cross-file import). */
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

/** True while a reader push, pop or deferred open is in flight: another push would land mid-transition. */
function transitionBusy(shell) {
    return shell.readerPopPending || shell.readerPushPending || shell.pendingReaderActive;
}

/** Global Settings pushed into the Library NavigationPane (libraryNav); never two Settings pages. */
function openSettings(shell) {
    if (transitionBusy(shell)) {
        debugLog.log("nav", "settings ignored: reader transition");
        return;
    }
    var stack = shell.activeStack();
    if (!stack) {
        return;
    }
    var existing = findPage(stack, "settingsPage");
    if (existing) {
        if (stack.top !== existing) {
            stack.navigateTo(existing);
        }
        return;
    }
    debugLog.log("nav", "push SettingsPage");
    debugLog.act("nav push settings");
    var page = shell.defSettings.createObject();
    page.styleRequested.connect(shell.openStyle);
    page.paperRequested.connect(shell.openPaper);
    page.controlsRequested.connect(function () { openControls(shell); });
    page.storageRequested.connect(function () { openStorage(shell); });
    page.resourceRequested.connect(function () { openResourceUse(shell); });
    stack.push(page);
}

/** Global About pushed into the Library NavigationPane (libraryNav); never two About pages. */
function openAbout(shell) {
    if (transitionBusy(shell)) {
        debugLog.log("nav", "about ignored: reader transition");
        return;
    }
    var stack = shell.activeStack();
    if (!stack) {
        return;
    }
    var existing = findPage(stack, "aboutPage");
    if (existing) {
        if (stack.top !== existing) {
            stack.navigateTo(existing);
        }
        return;
    }
    debugLog.log("nav", "push AboutPage");
    stack.push(shell.defAbout.createObject());
}

/** Storage page (read-only sizes, "Clear layout cache") pushed over Settings; one at a time. */
function openStorage(shell) {
    var stack = shell.activeStack();
    if (stack.top && stack.top.objectName === "storagePage") {
        return;
    }
    debugLog.log("nav", "push StoragePage");
    stack.push(shell.defStorage.createObject());
}

/** Resource use page (profile, animate page turns) pushed over Settings; one at a time. */
function openResourceUse(shell) {
    var stack = shell.activeStack();
    if (stack.top && stack.top.objectName === "resourceUsePage") {
        return;
    }
    var page = shell.defResourceUse.createObject();
    debugLog.log("nav", "push ResourceUsePage");
    stack.push(page);
}

function openControls(shell) {
    var stack = shell.activeStack();
    if (stack.top && stack.top.objectName === "controlsPage") {
        return;
    }
    debugLog.log("nav", "push ControlsPage");
    stack.push(shell.defControls.createObject());
}

import bb.cascades 1.3

// The three accepted guard forms: a block under `if (devToolsEnabled)`, an early return and a
// `visible: devToolsEnabled` binding on the same line.
Page {
    id: page
    function openTools() {
        if (!devToolsEnabled) {
            return null;
        }
        return selfTest.createPage();
    }
    Container {
        visible: devToolsEnabled; property var probe: perfProbe.value
    }
    onCreationCompleted: {
        if (devToolsEnabled) {
            perfProbe.markOnce("app_start_to_home");
            page.addAction(devToolsAction);
            page.addAction(screenshotAction);
        }
    }
}

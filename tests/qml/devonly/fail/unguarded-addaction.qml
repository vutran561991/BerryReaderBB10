// expect: dev-only identifier 'devToolsAction' used outside a devToolsEnabled guard
import bb.cascades 1.3

Page {
    onCreationCompleted: {
        page.addAction(devToolsAction);
    }
}

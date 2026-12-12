// expect: dev-only identifier 'perfProbe' used outside a devToolsEnabled guard
import bb.cascades 1.3

Page {
    onCreationCompleted: {
        perfProbe.markOnce("app_start_to_home");
    }
}

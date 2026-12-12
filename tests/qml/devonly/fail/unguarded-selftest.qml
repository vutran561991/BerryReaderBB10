// expect: dev-only identifier 'selfTest' used outside a devToolsEnabled guard
import bb.cascades 1.3

Page {
    function openTools() {
        var page = selfTest.createPage();
        return page;
    }
}

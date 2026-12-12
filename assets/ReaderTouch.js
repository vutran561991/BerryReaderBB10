// Touch handling of the reader page (moved out of ReaderPage.qml; behaviour
// unchanged). Not a ".pragma library": it uses the context objects inputController, readerViewport
// and debugLog. It holds no state; the drag state lives on the page's root container.
//
// `page` is the ReaderPage, `root` its root Container (touchDownY, lastTouchY, scrollDragging,
// pageUpX, pageUpY), `event` the TouchEvent, `width` the width of the reader area in pixels.

/** One touch event of the reader: a tap goes to inputController, a vertical drag scrolls. */
function handle(page, root, event, width) {
    // Logged to discover how Passport keyboard swipes are delivered.
    debugLog.log("touch", "type=" + event.touchType + " x=" + Math.round(event.windowX)
                 + " y=" + Math.round(event.windowY));
    if (event.isDown()) {
        root.touchDownY = event.windowY;
        root.lastTouchY = event.windowY;
        root.scrollDragging = false;
        inputController.touchDown(event.windowX, event.windowY);
    } else if (event.isMove()) {
        if (!page.paged) {
            if (!root.scrollDragging && Math.abs(event.windowY - root.touchDownY) > 12) {
                root.scrollDragging = true;
                inputController.touchCancel();
            }
            if (root.scrollDragging) {
                var dy = Math.round(root.lastTouchY - event.windowY);
                if (dy !== 0) {
                    readerViewport.scrollBy(dy);
                    root.lastTouchY = event.windowY;
                }
            }
        }
    } else if (event.isUp()) {
        page.reclaimFocus("tap");
        if (!root.scrollDragging) {
            inputController.touchUp(event.windowX, event.windowY, width,
                                    Math.round(root.pageUpX), Math.round(root.pageUpY));
        }
        root.scrollDragging = false;
        root.pageUpX = -1;
        root.pageUpY = -1;
    } else if (event.isCancel()) {
        root.scrollDragging = false;
        inputController.touchCancel();
    }
}

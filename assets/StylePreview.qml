import bb.cascades 1.3
// QtQuick types (Connections) are only available through an aliased import.
import QtQuick 1.0 as QtQuick
import "UiTokens.js" as Tokens

// Sample of the draft style in the Typography and Paper Sheets:
// an ImageView fed by the C++ context object `stylePreview`, which shows frames that the engine
// paints on its own bounded path. It never shows or moves the reading page.
//
// The context object has ONE surface, so only one instance of this component is active at a time.
// The Sheet that owns the instances hands the surface over: suspend() on the one going away, then
// activate() on the one that comes on top; release() when the Sheet closes. The frame is asked for
// at the size of the laid-out Container (same aspect, scaled down uniformly into 1024 per side and
// 1 MiB, never stretched or raised); the ImageView fits it with AspectFit, so what is shown is a
// sample of the style and not a 1:1 image of the reading page.
Container {
    id: root
    objectName: "stylePreview"
    layout: DockLayout {}
    horizontalAlignment: HorizontalAlignment.Fill
    preferredHeight: ui.du(Tokens.previewHeight)

    // True while this instance owns the surface.
    property bool active: false
    // Last draft shown, drawn again when the laid-out size changes.
    property variant lastDraft: null

    // Takes the surface. Size comes from the frame when it is laid out already; otherwise the layout
    // update asks for it and the preview is drawn again once the size has settled.
    function activate() {
        root.active = true;
        stylePreview.attach(frame);
        stylePreview.requestFrameSize(Math.round(frameLayout.layoutFrame.width), Math.round(frameLayout.layoutFrame.height), true);
    }
    // Gives the surface up (the Sheet shows another page); keeps the draft for the next activate().
    function suspend() {
        if (root.active) {
            root.active = false;
            stylePreview.detach();
        }
    }
    function show(draft) {
        root.lastDraft = draft;
        readerSettings.previewStyle(draft);
    }
    // Drops waiting and running work and frees the frame buffer.
    function release() {
        root.active = false;
        readerSettings.cancelPreview();
        stylePreview.detach();
    }

    ImageView {
        id: frame
        horizontalAlignment: HorizontalAlignment.Fill
        verticalAlignment: VerticalAlignment.Fill
        scalingMethod: ScalingMethod.AspectFit
    }

    attachedObjects: [
        LayoutUpdateHandler {
            id: frameLayout
            onLayoutFrameChanged: {
                // 0 and tiny changes are dropped and bursts coalesced in C++.
                if (root.active) {
                    stylePreview.requestFrameSize(Math.round(layoutFrame.width), Math.round(layoutFrame.height), false);
                }
            }
        },
        QtQuick.Connections {
            target: stylePreview
            onFrameSizeChanged: {
                if (root.active && root.lastDraft) {
                    readerSettings.previewStyle(root.lastDraft);
                }
            }
        }
    ]
}

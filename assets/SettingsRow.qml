import bb.cascades 1.3
import "UiTokens.js" as Tokens

// One tappable row of a settings list: the title on the left, an
// optional value in secondary colour and the chevron on the right, then a divider. The owner
// handles `clicked`.
//
// Feedback: the whole row (padding included) is the hit target. While a finger is down on it
// the row shows the highlight colour (Tokens.colorHighlight, the kit's row highlight); it clears on
// release, when the finger leaves the row, or when the scroll view takes the gesture (touch
// cancel). A native TapHandler still decides the activation, so a hold that drags out of the row
// never activates it, and the touch handler never consumes the event, so scrolling is unaffected.
// Keyboard: the row can take key focus (FocusPolicy.Key, touch never focuses it, so no focus is
// left behind after a tap); a focused row shows the same highlight and Enter or Space activates it.
// A ListView with a CustomListItem would give the stock highlight, but a ListView inside the
// settings ScrollView would fight it for scrolling, so the rows stay Containers.
Container {
    id: row
    property string title: ""
    property string value: ""
    // True while a finger is down on the row (not a committed state; reset on up/cancel/leave).
    property bool pressed: false

    signal clicked()

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill

    Container {
        id: body
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        horizontalAlignment: HorizontalAlignment.Fill
        minHeight: ui.du(Tokens.rowHeight)
        topPadding: ui.du(1); bottomPadding: ui.du(1)
        focusPolicy: FocusPolicy.Key
        background: (row.pressed || body.focused) ? Color.create(Tokens.colorHighlight) : Color.Transparent
        accessibility.name: row.value.length > 0 ? row.title + ", " + row.value : row.title
        gestureHandlers: [
            TapHandler {
                onTapped: {
                    debugLog.act("settings row tap title=" + row.title);
                    row.clicked();
                }
            }
        ]
        keyListeners: [
            KeyListener {
                onKeyPressed: {
                    // Numbers only; the key codes are unverified on a device.
                    debugLog.act("settings row key=" + event.key + " unicode=" + event.unicode + " activates="
                                 + (event.key === 13 || event.key === 10 || event.key === 32) + " title=" + row.title);
                    // Unicode of Enter (13 or 10) and Space (32): the keys that activate a focused row.
                    if (event.key === 13 || event.key === 10 || event.key === 32) {
                        row.clicked();
                    }
                }
            }
        ]
        onTouch: {
            if (event.isDown()) {
                row.pressed = true;
            } else if (event.isMove()) {
                // Dragging out of the row ends the press (the tap will not fire either).
                row.pressed = event.localX >= 0 && event.localX <= bodyLayout.layoutFrame.width
                              && event.localY >= 0 && event.localY <= bodyLayout.layoutFrame.height;
            } else {
                row.pressed = false;
            }
        }
        attachedObjects: [
            LayoutUpdateHandler { id: bodyLayout }
        ]
        // The children do not take touch themselves, so the row body is the touch target and
        // localX/localY below are in its own coordinates.
        Label {
            touchPropagationMode: TouchPropagationMode.None
            text: row.title
            textFormat: TextFormat.Plain
            multiline: true
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
        }
        Label {
            touchPropagationMode: TouchPropagationMode.None
            text: row.value
            textFormat: TextFormat.Plain
            visible: row.value.length > 0
            verticalAlignment: VerticalAlignment.Center
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
        ImageView {
            touchPropagationMode: TouchPropagationMode.None
            imageSource: "asset:///icons/next.png"
            verticalAlignment: VerticalAlignment.Center
            preferredWidth: ui.du(3)
            preferredHeight: ui.du(3)
            scalingMethod: ScalingMethod.AspectFit
        }
    }
    Divider {}
}

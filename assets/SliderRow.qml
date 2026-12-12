import bb.cascades 1.3
import "UiTokens.js" as Tokens

// A labelled native Slider: the title on the left and the current value
// in the accent colour on the right, the slider, then the end labels under it. The owner keeps the
// value: `moved(newValue)` reports the live position (from immediateValue, so it follows the drag;
// the argument is not called `value`, which is also a property of this row) and the owner writes
// it back to `value` when it accepts it. All texts are app strings.
Container {
    id: row
    property string title: ""
    property string valueText: ""
    property alias fromValue: slider.fromValue
    property alias toValue: slider.toValue
    property alias value: slider.value
    property string startText: ""
    property string endText: ""

    signal moved(real newValue)

    layout: StackLayout {}
    horizontalAlignment: HorizontalAlignment.Fill

    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        horizontalAlignment: HorizontalAlignment.Fill
        Label {
            text: row.title
            textFormat: TextFormat.Plain
            verticalAlignment: VerticalAlignment.Center
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
        }
        Label {
            text: row.valueText
            textFormat: TextFormat.Plain
            verticalAlignment: VerticalAlignment.Center
            textStyle.base: SystemDefaults.TextStyles.PrimaryText
            textStyle.color: Color.create(Tokens.colorAccent)
        }
    }
    Slider {
        id: slider
        horizontalAlignment: HorizontalAlignment.Fill
        onImmediateValueChanged: row.moved(immediateValue)
    }
    Container {
        layout: StackLayout { orientation: LayoutOrientation.LeftToRight }
        horizontalAlignment: HorizontalAlignment.Fill
        visible: row.startText.length > 0 || row.endText.length > 0
        Label {
            text: row.startText
            textFormat: TextFormat.Plain
            layoutProperties: StackLayoutProperties { spaceQuota: 1 }
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
        Label {
            text: row.endText
            textFormat: TextFormat.Plain
            textStyle.base: SystemDefaults.TextStyles.SmallText
            textStyle.color: Color.create(Tokens.colorTextSecondary)
        }
    }
}

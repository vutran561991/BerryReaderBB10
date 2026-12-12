// expect: Label.leftPadding is not supported on the device
import bb.cascades 1.3

Page {
    Container {
        Label {
            text: "padded"
            leftPadding: 20
        }
    }
}

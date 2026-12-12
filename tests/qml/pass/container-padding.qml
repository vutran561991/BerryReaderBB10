import bb.cascades 1.3

// Padding belongs on the Container around a Label (Label padding is refused on 10.3).
Page {
    Container {
        leftPadding: 20; rightPadding: 20
        Label { text: "padded by its container" }
    }
}

// expect: duplicate id 'same'
import bb.cascades 1.3

Page {
    Container {
        Label { id: same }
        Label { id: same }
    }
}

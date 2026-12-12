// expect: unknown type 'Timer' (not in imported SDK modules) ('Timer' is a QtQuick type
import bb.cascades 1.3

Page {
    attachedObjects: [
        Timer { interval: 100 }
    ]
}

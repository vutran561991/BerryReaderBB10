// expect: module 'QtQuick' version 1.2 is not installed in the SDK
import bb.cascades 1.3
import QtQuick 1.2 as QtQuick

Page {
    attachedObjects: [
        QtQuick.Timer { interval: 100 }
    ]
}

// expect: has no member 'onNoSuchSignal'
import bb.cascades 1.3

Page {
    TextField {
        input.onNoSuchSignal: console.log("go")
    }
}

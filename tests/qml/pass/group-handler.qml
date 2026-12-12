// A signal handler on a group property (`input.onSubmitted`) names a signal of the group object.
import bb.cascades 1.3

Page {
    TextField {
        input.submitKey: SubmitKey.Search
        input.onSubmitted: console.log("go")
    }
}

import bb.cascades 1.3

// An ActionItem that is always placed in the overflow (the quick menu). Used by ReaderPage to keep
// the page under the file-size limit; the page sets title, imageSource, enabled and onTriggered.
ActionItem {
    ActionBar.placement: ActionBarPlacement.InOverflow
}

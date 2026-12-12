.pragma library
// The draft of the Typography and Paper Sheets: one plain JS object with the
// keys of ReaderSettings.currentDraft() (font, fontSize, lineHeight, margin, align,
// paragraphSpacing, firstLineIndent, paper, paperCustom, paperCustomControls). Pure helpers, no QObject is kept and
// no text is translated here. The Sheet root holds the object in a `variant` property and
// replaces it as a whole, so every binding on it updates.

/** A copy of the committed style (the map ReaderSettings.currentDraft() returned). */
function fromMap(map) {
    var draft = {};
    for (var key in map) {
        draft[key] = map[key];
    }
    return draft;
}

/** A new draft equal to `draft` except that `key` has `value`. */
function withValue(draft, key, value) {
    var next = fromMap(draft);
    next[key] = value;
    return next;
}

/** True when both drafts hold the same values. */
function same(a, b) {
    for (var key in a) {
        if (a[key] !== b[key]) {
            return false;
        }
    }
    for (var other in b) {
        if (!(other in a)) {
            return false;
        }
    }
    return true;
}

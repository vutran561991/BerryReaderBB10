import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Custom colours, pushed inside the Paper Sheet: two controls, warmth of the page and
// contrast of the text. They produce one resolved colour pair (C++ ReaderSettings, the same core
// formula as the contrast check; no formula is repeated here), and the pair is what the draft
// stores, so a later change of the formula never recolours a saved page.
//
// Contract with the Sheet: the Sheet calls `load(info)` once after creating the page, with the map
// of readerSettings.paperControlsFor(draft controls, draft pair): `known` (true when the positions
// of the pair are remembered and reproduce it), `warmth` and `ink`. When they are not known (a pair
// saved before positions were stored) the controls are shown dimmed at the middle as a placeholder
// and nothing changes until the user moves one; opening never changes the colour. The page reports
// every change with `pairChosen(pair, controls)`: the resolved pair and the positions it came from
// ("w=N;k=N"); the Sheet keeps both in its draft, so Back and reopen inside the Sheet restore them.
// The handlers use the immediate value of the control that moved and of the other control, so the
// pair follows the drag, and nothing writes back from the draft to a control (no feedback loop).
// `preview` is the sample of the draft shown here so that a colour change is seen where it is made;
// the Sheet owns the surface hand-over (suspend the root sample, activate this one, and back on pop).
Page {
    id: page
    objectName: "customPaperPage"
    signal pairChosen(string pair, string controls)
    // Last answer of readerSettings.customPaperFromControls().
    property real contrast: 0
    property bool darkened: false
    // False while load() sets the controls: those changes are not user input.
    property bool ready: false
    // The positions are remembered (or the user has moved a control since).
    property bool known: false
    // Last positions that were reported or loaded; a repeated report of the same pair is skipped.
    property int lastWarmth: -1
    property int lastInk: -1
    // Last resolved pair (colours only), for the action trace.
    property string lastPair: ""
    // Positions of the last traced release: a programmatic change of a slider is not a release.
    property int relWarmth: -1
    property int relInk: -1
    // The sample of this page (the Sheet activates and feeds it).
    property alias preview: samplePreview

    function load(info) {
        page.ready = false;
        if (info.known) {
            warmth.value = info.warmth;
            ink.value = info.ink;
            page.lastWarmth = info.warmth;
            page.lastInk = info.ink;
            var r = readerSettings.customPaperFromControls(info.warmth, info.ink);
            page.contrast = r.contrast;
            page.darkened = r.ink > info.ink;
            page.known = true;
        } else {
            // The placeholder is also the last reported pair, so a change signal that arrives after
            // `ready` is true (delayed) is the same pair and is skipped: opening never recolours.
            page.lastWarmth = 50;
            page.lastInk = 50;
            warmth.value = 50;
            ink.value = 50;
            page.known = false;
        }
        page.relWarmth = page.lastWarmth;
        page.relInk = page.lastInk;
        page.ready = true;
        debugLog.act("custom load known=" + page.known + " w=" + page.lastWarmth + " k=" + page.lastInk
                     + (info.known ? "" : " restored=unknown"));
    }

    // `w` and `k` are the immediate values of both controls.
    function moved(w, k) {
        if (!page.ready) {
            return;
        }
        var rw = Math.round(w);
        var rk = Math.round(k);
        if (rw === page.lastWarmth && rk === page.lastInk) {
            return;
        }
        page.lastWarmth = rw;
        page.lastInk = rk;
        page.known = true;
        var r = readerSettings.customPaperFromControls(rw, rk);
        page.contrast = r.contrast;
        page.darkened = r.ink > rk;
        page.lastPair = r.pair;
        page.pairChosen(r.pair, r.controls);
    }

    // One trace line per released slider: both positions, the resolved pair and its contrast.
    function released(axis) {
        var w = Math.round(warmth.value);
        var k = Math.round(ink.value);
        if (page.ready && (w !== page.relWarmth || k !== page.relInk)) {
            page.relWarmth = w;
            page.relInk = k;
            debugLog.act("custom release axis=" + axis + " w=" + w + " k=" + k
                         + " pair=" + page.lastPair + " contrast=" + page.contrast.toFixed(2) + " known=" + page.known);
        }
    }

    titleBar: TitleBar { title: qsTr("Custom colours") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            StylePreview { id: samplePreview }

            Label { text: qsTr("Page warmth"); topMargin: ui.du(Tokens.sectionGap) }
            Slider {
                id: warmth
                fromValue: 0
                toValue: 100
                opacity: page.known ? 1.0 : 0.4
                onImmediateValueChanged: page.moved(immediateValue, ink.immediateValue)
                // Release only (valueChanged), never every drag tick.
                onValueChanged: page.released("warmth")
            }
            Label { text: qsTr("Text contrast"); topMargin: ui.du(Tokens.sectionGap) }
            Slider {
                id: ink
                fromValue: 0
                toValue: 100
                opacity: page.known ? 1.0 : 0.4
                onImmediateValueChanged: page.moved(warmth.immediateValue, immediateValue)
                onValueChanged: page.released("ink")
            }
            Label {
                text: qsTr("These colours were saved before the controls were remembered. Move a control to choose new colours.")
                visible: !page.known
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: qsTr("Contrast %1 : 1").arg(page.contrast.toFixed(1))
                visible: page.contrast > 0
                topMargin: ui.du(Tokens.sectionGap)
            }
            Label {
                text: qsTr("The text was darkened to stay readable.")
                visible: page.darkened
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
            Label {
                text: qsTr("The colours are saved when you apply Paper.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
}

import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Paragraph layout, pushed inside the Typography Sheet. It edits the draft of the
// Sheet only: every choice is reported with `valueChanged(key, value)` and the Sheet answers by
// setting `draft`. Nothing is saved here; Back keeps the draft. The sample on the Sheet root is
// updated by the Sheet.
Page {
    id: page
    objectName: "paragraphLayoutPage"
    // The Sheet's draft (a plain object, see StyleDraft.js).
    property variant draft
    signal valueChanged(string key, variant value)

    titleBar: TitleBar { title: qsTr("Paragraph layout") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding)
            topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            DropDown {
                title: qsTr("Alignment")
                Option { text: qsTr("As in the book"); value: "book"; selected: page.draft.align === "book" }
                Option { text: qsTr("Left"); value: "left"; selected: page.draft.align === "left" }
                Option { text: qsTr("Justified"); value: "justify"; selected: page.draft.align === "justify" }
                onSelectedValueChanged: {
                    if (selectedValue !== undefined && selectedValue !== page.draft.align) {
                        page.valueChanged("align", selectedValue);
                    }
                }
            }
            DropDown {
                title: qsTr("Margins")
                Option { text: qsTr("None"); value: 0; selected: page.draft.margin === 0 }
                Option { text: qsTr("Narrow"); value: 10; selected: page.draft.margin === 10 }
                Option { text: qsTr("Normal"); value: 20; selected: page.draft.margin === 20 }
                Option { text: qsTr("Wide"); value: 30; selected: page.draft.margin === 30 }
                Option { text: qsTr("Extra wide"); value: 40; selected: page.draft.margin === 40 }
                onSelectedValueChanged: {
                    if (selectedValue !== undefined && selectedValue !== page.draft.margin) {
                        page.valueChanged("margin", selectedValue);
                    }
                }
            }
            DropDown {
                title: qsTr("Paragraph spacing")
                Option { text: qsTr("Compact"); value: "compact"; selected: page.draft.paragraphSpacing === "compact" }
                Option { text: qsTr("Normal"); value: "normal"; selected: page.draft.paragraphSpacing === "normal" }
                Option { text: qsTr("Open"); value: "open"; selected: page.draft.paragraphSpacing === "open" }
                onSelectedValueChanged: {
                    if (selectedValue !== undefined && selectedValue !== page.draft.paragraphSpacing) {
                        page.valueChanged("paragraphSpacing", selectedValue);
                    }
                }
            }
            DropDown {
                title: qsTr("First-line indent")
                Option { text: qsTr("As in the book"); value: "book"; selected: page.draft.firstLineIndent === "book" }
                Option { text: qsTr("None"); value: "none"; selected: page.draft.firstLineIndent === "none" }
                // Symbol-only labels are not language-specific.
                Option { text: "1 em"; value: "1em"; selected: page.draft.firstLineIndent === "1em" }
                Option { text: "1.5 em"; value: "1.5em"; selected: page.draft.firstLineIndent === "1.5em" }
                onSelectedValueChanged: {
                    if (selectedValue !== undefined && selectedValue !== page.draft.firstLineIndent) {
                        page.valueChanged("firstLineIndent", selectedValue);
                    }
                }
            }
            Label {
                text: qsTr("Changes are saved when you apply Typography.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }
}

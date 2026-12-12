import bb.cascades 1.3
import "UiTokens.js" as Tokens

// Native About page opened from the Application Menu (S2).
// Shows factual application metadata matching bar-descriptor.xml and docs/ARCHITECTURE.md.
Page {
    id: page
    objectName: "aboutPage"

    titleBar: TitleBar { title: qsTr("About") }

    ScrollView {
        Container {
            layout: StackLayout {}
            leftPadding: ui.du(Tokens.pagePadding); rightPadding: ui.du(Tokens.pagePadding); topPadding: ui.du(Tokens.pagePadding); bottomPadding: ui.du(Tokens.pagePadding)

            Label {
                text: "BerryReader"
                textStyle.base: SystemDefaults.TextStyles.BigText
            }
            // Literal: no verified runtime API reads the BAR version on BB10. Keep in sync with
            // bar-descriptor.xml <versionNumber>.
            Label {
                text: qsTr("Version %1").arg("1.0.0")
                textStyle.base: SystemDefaults.TextStyles.SubtitleText
            }
            Label {
                text: qsTr("Offline ebook reader for BlackBerry 10 using the native C++ renderer.")
                topMargin: ui.du(Tokens.sectionGap)
                multiline: true
            }

            Label {
                text: qsTr("Supported formats")
                topMargin: ui.du(Tokens.sectionBreak)
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                text: qsTr("EPUB, TXT, MOBI, PRC and AZW3 (DRM-free). Original ebook files are read-only.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }

            Label {
                text: qsTr("Privacy")
                topMargin: ui.du(Tokens.sectionBreak)
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                text: qsTr("No account, no telemetry and no background network requests. Optional Open Library metadata lookup is off by default and runs only when you start a search.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }

            Label {
                text: qsTr("Open-source components")
                topMargin: ui.du(Tokens.sectionBreak)
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }
            Label {
                text: qsTr("HarfBuzz (MIT), libmobi (LGPL-3.0-or-later), Literata and Noto fonts (SIL OFL), plus BB10 platform FreeType, ICU, libxml2 and zlib.")
                multiline: true
                textStyle.base: SystemDefaults.TextStyles.SmallText
            }
        }
    }

    onCreationCompleted: debugLog.log("nav", "AboutPage created")
}

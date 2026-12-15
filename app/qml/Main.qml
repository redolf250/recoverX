import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

ApplicationWindow {
    id: root
    width: 1360
    height: 860
    minimumWidth: 1100
    minimumHeight: 680
    visible: true
    title: "RecoverX — " + (backend.hasSource ? backend.sourceName : qsTr("no source"))
    color: Theme.bg

    property int page: startPage
    property url destFolder: ""

    Binding { target: Theme; property: "dark"; value: backend.theme === "dark" }

    readonly property var pages: [
        { name: qsTr("Overview"), glyph: "◈" },
        { name: qsTr("Devices"), glyph: "▣" },
        { name: qsTr("New Recovery"), glyph: "✦" },
        { name: qsTr("Acquisition"), glyph: "⛁" },
        { name: qsTr("Scan Results"), glyph: "☰" },
        { name: qsTr("Hex Viewer"), glyph: "⌗" },
        { name: qsTr("Settings"), glyph: "⚙" }
    ]

    function go(i) { root.page = i }

    FileDialog {
        id: openImageDialog
        title: qsTr("Open a disk image (read-only)")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Disk images (*.img *.dd *.raw *.bin *.iso *.001)"), qsTr("All files (*)")]
        onAccepted: { if (backend.openImage(selectedFile)) root.go(1) }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---------------- sidebar ----------------
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 236
            color: Theme.sidebar
            border.color: Theme.border
            border.width: 1

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 4

                RowLayout {
                    Layout.bottomMargin: 18
                    Layout.topMargin: 6
                    spacing: 10
                    Rectangle {
                        width: 34; height: 34; radius: 9
                        gradient: Gradient {
                            GradientStop { position: 0; color: Theme.accent }
                            GradientStop { position: 1; color: Theme.dark ? "#3a56b8" : "#1b46b8" }
                        }
                        Text { anchors.centerIn: parent; text: "R"; color: "white"; font.pixelSize: 19; font.weight: Font.Bold; font.family: Theme.font }
                    }
                    ColumnLayout {
                        spacing: 0
                        Text { text: "RecoverX"; color: Theme.text; font.pixelSize: 17; font.weight: Font.Bold; font.family: Theme.font }
                        Text { text: qsTr("Recovery & forensics"); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.font }
                    }
                }

                Repeater {
                    model: root.pages
                    NavButton {
                        text: modelData.name
                        glyph: modelData.glyph
                        current: root.page === index
                        onClicked: root.go(index)
                    }
                }

                Item { Layout.fillHeight: true }

                Card {
                    Layout.fillWidth: true
                    padding: 12
                    raised: true
                    Text { text: qsTr("READ-ONLY ENGINE"); color: Theme.good; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; font.letterSpacing: 0.8 }
                    Text {
                        text: qsTr("Sources are never written to. Recovered files go to a separate destination.")
                        color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font
                        wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                }
                Text {
                    text: "v" + backend.engineVersion + "  ·  " + backend.signaturePack
                    color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.font
                    Layout.topMargin: 6
                }
            }
        }

        // ---------------- content ----------------
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // top bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                color: Theme.bg
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 28
                    anchors.rightMargin: 28
                    spacing: 14
                    Text {
                        text: root.pages[root.page].name
                        color: Theme.text; font.pixelSize: 22; font.weight: Font.DemiBold; font.family: Theme.font
                        Accessible.role: Accessible.Heading
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        Layout.preferredHeight: 36
                        Layout.preferredWidth: srcRow.implicitWidth + 28
                        radius: 18
                        color: Theme.surface
                        border.color: Theme.border
                        RowLayout {
                            id: srcRow
                            anchors.centerIn: parent
                            spacing: 8
                            Text { text: "SOURCE"; color: Theme.textFaint; font.pixelSize: 10; font.weight: Font.Bold; font.family: Theme.font; font.letterSpacing: 1 }
                            Text {
                                text: backend.hasSource ? backend.sourceName : qsTr("none selected")
                                color: backend.hasSource ? Theme.text : Theme.textDim
                                font.pixelSize: 13; font.family: Theme.font
                                elide: Text.ElideMiddle; Layout.maximumWidth: 260
                            }
                            Chip { visible: backend.hasSource; text: backend.sourceKind; tone: "accent" }
                        }
                    }
                    SecondaryButton { text: qsTr("Open image…"); onClicked: openImageDialog.open() }
                }
            }

            // error banner
            Rectangle {
                visible: backend.errorText !== ""
                Layout.fillWidth: true
                Layout.leftMargin: 28; Layout.rightMargin: 28
                Layout.preferredHeight: errText.implicitHeight + 20
                radius: Theme.radiusSmall
                color: Theme.badSoft
                border.color: Theme.bad
                RowLayout {
                    anchors.fill: parent; anchors.margins: 10
                    Text { id: errText; text: "✕  " + backend.errorText; color: Theme.bad; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    SecondaryButton { text: qsTr("Dismiss"); implicitHeight: 28; onClicked: backend.clearError() }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.page

                OverviewPage { onNavigate: (i) => root.go(i); onOpenImage: openImageDialog.open() }
                DevicesPage { onNavigate: (i) => root.go(i); onOpenImage: openImageDialog.open() }
                NewRecoveryPage { dest: root.destFolder; onDestChanged: root.destFolder = dest; onNavigate: (i) => root.go(i) }
                AcquisitionPage { onNavigate: (i) => root.go(i) }
                ResultsPage { dest: root.destFolder; onDestChanged: root.destFolder = dest }
                HexPage { }
                SettingsPage { }
            }

            // status bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                color: Theme.sidebar
                border.color: Theme.border
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 28; anchors.rightMargin: 28
                    spacing: 12
                    Rectangle {
                        width: 8; height: 8; radius: 4
                        color: backend.busy ? Theme.warn : Theme.good
                    }
                    Text { text: backend.busy ? qsTr("Working") : qsTr("Ready"); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; font.weight: Font.DemiBold }
                    Text { text: backend.statusText; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true }
                    ProgressBar {
                        visible: backend.busy
                        Layout.preferredWidth: 160
                        from: 0; to: 1; value: backend.progress
                        Accessible.name: qsTr("Progress")
                    }
                }
            }
        }
    }
}

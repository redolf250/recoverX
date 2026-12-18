import QtQuick
import QtQuick.Window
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
    x: Screen.width > 0 ? (Screen.width - width) / 2 : x
    y: Screen.height > 0 ? (Screen.height - height) / 2 : y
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
        { name: qsTr("Investigations"), glyph: "☷" },
        { name: qsTr("Reports"), glyph: "▤" },
        { name: qsTr("Settings"), glyph: "⚙" }
    ]

    function go(i) { root.page = i }

    // ---- Forensic Mode: every action must be attributable (SRS 2.4) ----
    Popup {
        id: forensicPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 520
        modal: true
        padding: 22
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radius }
        property string formError: ""
        onOpened: { opField.text = backend.operatorName; caseField.text = backend.caseId; evField.text = backend.evidenceId; formError = "" }
        ColumnLayout {
            width: parent.width
            spacing: 10
            Text { text: qsTr("Start Forensic Mode"); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font }
            Text {
                text: qsTr("Forensic Mode examines images (not live drives), hashes the image before and after each scan, attributes every action to you, and keeps a tamper-evident audit trail. Sessions are retention-locked.")
                color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Repeater {
                model: [ { l: qsTr("Examiner name (required)"), k: 0 }, { l: qsTr("Case identifier (required)"), k: 1 }, { l: qsTr("Evidence identifier"), k: 2 } ]
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 3
                    Text { text: modelData.l; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font }
                    TextField {
                        id: tf
                        Layout.fillWidth: true
                        color: Theme.text; font.family: Theme.font; font.pixelSize: 14
                        Accessible.name: modelData.l
                        background: Rectangle { radius: Theme.radiusSmall; color: Theme.surfaceAlt; border.color: tf.activeFocus ? Theme.accent : Theme.border }
                        Component.onCompleted: { if (modelData.k === 0) opField = tf; else if (modelData.k === 1) caseField = tf; else evField = tf }
                    }
                }
            }
            WarningBox { tone: "bad"; title: forensicPopup.formError; visible: forensicPopup.formError !== "" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: forensicPopup.close() }
                PrimaryButton {
                    text: qsTr("Start Forensic Mode")
                    onClicked: {
                        if (backend.setMode("forensic", opField.text, caseField.text, evField.text)) forensicPopup.close()
                        else forensicPopup.formError = backend.errorText
                    }
                }
            }
        }
    }
    property var opField: null
    property var caseField: null
    property var evField: null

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

        // ---------------- sidebar (collapsible) ----------------
        Rectangle {
            id: sidebar
            Layout.fillHeight: true
            Layout.preferredWidth: backend.sidebarCollapsed ? 64 : 236
            Behavior on Layout.preferredWidth { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            clip: true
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
                        visible: !backend.sidebarCollapsed
                        width: 34; height: 34; radius: 9
                        gradient: Gradient {
                            GradientStop { position: 0; color: Theme.accent }
                            GradientStop { position: 1; color: Theme.dark ? "#3a56b8" : "#1b46b8" }
                        }
                        Text { anchors.centerIn: parent; text: "R"; color: "white"; font.pixelSize: 19; font.weight: Font.Bold; font.family: Theme.font }
                    }
                    ColumnLayout {
                        visible: !backend.sidebarCollapsed
                        spacing: 0
                        Text { text: "RecoverX"; color: Theme.text; font.pixelSize: 17; font.weight: Font.Bold; font.family: Theme.font }
                        Text { text: qsTr("Recovery & forensics"); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.font }
                    }
                    Item { Layout.fillWidth: true; visible: !backend.sidebarCollapsed }
                    SecondaryButton {
                        text: backend.sidebarCollapsed ? "›" : "‹"
                        implicitWidth: 26; implicitHeight: 26
                        leftPadding: 0; rightPadding: 0
                        font.pixelSize: 15
                        Accessible.name: backend.sidebarCollapsed ? qsTr("Expand sidebar") : qsTr("Collapse sidebar")
                        onClicked: backend.sidebarCollapsed = !backend.sidebarCollapsed
                    }
                }

                Repeater {
                    model: root.pages
                    NavButton {
                        text: modelData.name
                        glyph: modelData.glyph
                        current: root.page === index
                        collapsed: backend.sidebarCollapsed
                        onClicked: root.go(index)
                    }
                }

                Item { Layout.fillHeight: true }

                Card {
                    visible: !backend.sidebarCollapsed
                    Layout.fillWidth: true
                    padding: 12
                    raised: true
                    Text { text: qsTr("MODE"); color: Theme.textFaint; font.pixelSize: 10; font.weight: Font.Bold; font.family: Theme.font; font.letterSpacing: 1 }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 0
                        Repeater {
                            model: [ { m: "recovery", t: qsTr("Recovery") }, { m: "forensic", t: qsTr("Forensic") } ]
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 30
                                radius: 6
                                color: backend.mode === modelData.m ? Theme.accentButton : "transparent"
                                border.color: backend.mode === modelData.m ? Theme.accentButton : Theme.border
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.t
                                Accessible.checked: backend.mode === modelData.m
                                Text { anchors.centerIn: parent; text: modelData.t; color: backend.mode === modelData.m ? "#ffffff" : Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: { if (modelData.m === "forensic") forensicPopup.open(); else backend.setMode("recovery", "", "", "") }
                                }
                            }
                        }
                    }
                    Text {
                        text: backend.mode === "forensic" ? qsTr("%1 · case %2").arg(backend.operatorName).arg(backend.caseId) : qsTr("Sources are only ever read. Recovered files go to a separate destination.")
                        color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font
                        wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                }
                Chip {
                    visible: backend.sidebarCollapsed
                    Layout.alignment: Qt.AlignHCenter
                    text: backend.mode === "forensic" ? qsTr("For") : qsTr("Rec")
                    tone: backend.mode === "forensic" ? "warn" : "accent"
                    Accessible.name: backend.mode === "forensic" ? qsTr("Forensic mode active") : qsTr("Recovery mode active")
                }
                Text {
                    visible: !backend.sidebarCollapsed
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
                    Chip { visible: backend.mode === "forensic"; text: qsTr("Forensic Mode"); tone: "warn"; glyph: "⚖" }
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
                InvestigationsPage { onNavigate: (i) => root.go(i) }
                ReportsPage { }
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

import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: page
    signal navigate(int index)
    signal openImage()
    property int pendingRow: -1

    // FR-DEV-005/006: explicit confirmation with plain-language risks before any raw device is opened
    Popup {
        id: confirm
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 560
        modal: true
        padding: 22
        closePolicy: Popup.CloseOnEscape
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radius }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Text { text: qsTr("Read this device?"); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font }
            Text {
                text: qsTr("RecoverX will only read from it. Nothing is written to the device.")
                color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Repeater {
                model: page.pendingRow >= 0 ? backend.deviceWarnings(page.pendingRow) : []
                WarningBox { Layout.fillWidth: true; tone: index === 0 ? "warn" : "accent"; lines: [modelData] }
            }
            AppCheckBox {
                id: understood
                text: qsTr("I understand and want to read this device")
                font.family: Theme.font; font.pixelSize: 13
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: confirm.close() }
                PrimaryButton {
                    text: qsTr("Use as source")
                    enabled: understood.checked
                    onClicked: { if (backend.openDevice(page.pendingRow, true)) { confirm.close(); } }
                }
            }
        }
        onOpened: understood.checked = false
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28; anchors.rightMargin: 28; anchors.bottomMargin: 20
        spacing: Theme.gap

        // device list
        ColumnLayout {
            Layout.fillWidth: true; Layout.preferredWidth: 3
            Layout.fillHeight: true
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                SectionTitle { title: qsTr("Storage devices"); subtitle: qsTr("Raw drives need administrator rights. Disk images never do.") }
                Item { Layout.fillWidth: true }
                SecondaryButton { text: qsTr("Refresh"); onClicked: backend.refreshDevices() }
                PrimaryButton { text: qsTr("Open disk image…"); onClicked: page.openImage() }
            }
            ListView {
                id: list
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; spacing: 10
                model: backend.devices
                delegate: Rectangle {
                    width: ListView.view.width
                    height: body.implicitHeight + 28
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.border
                    RowLayout {
                        id: body
                        anchors.fill: parent; anchors.margins: 14
                        spacing: 14
                        Text { text: kind === "volume" ? "▭" : "▮"; color: Theme.accent; font.pixelSize: 26; font.family: Theme.font }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 5
                            Text { text: name; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { text: detail.split("\n").slice(-1)[0]; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.mono }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Chip { text: kind; tone: "neutral" }
                                Chip { text: transport; tone: transport === "unavailable" ? "neutral" : "accent" }
                                Chip { text: qsTr("sector %1").arg(sector); tone: "neutral" }
                                Chip { visible: removable; text: qsTr("removable"); tone: "neutral" }
                                Chip { visible: mounted; text: qsTr("mounted"); tone: "warn"; glyph: "!" }
                                Chip { visible: isSystem; text: qsTr("system disk"); tone: "bad"; glyph: "!" }
                            }
                        }
                        ColumnLayout {
                            spacing: 8
                            Text { text: capacity; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; font.family: Theme.font; Layout.alignment: Qt.AlignRight }
                            SecondaryButton {
                                text: qsTr("Use as source")
                                Layout.alignment: Qt.AlignRight
                                onClicked: { page.pendingRow = index; confirm.open() }
                            }
                        }
                    }
                }
            }
        }

        // current source + partitions
        Card {
            Layout.fillWidth: true; Layout.preferredWidth: 2
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignTop
            SectionTitle { title: qsTr("Current source"); subtitle: backend.hasSource ? backend.sourceName : qsTr("Nothing selected yet") }
            ColumnLayout {
                visible: backend.hasSource
                Layout.fillWidth: true
                spacing: 8
                InfoRow { label: qsTr("Type"); value: backend.sourceKind }
                InfoRow { label: qsTr("Size"); value: backend.sourceSizeText }
                InfoRow { label: qsTr("Location"); value: backend.sourcePath; mono: true }
                Text { text: backend.partitionSummary; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Repeater {
                    model: backend.sourceWarnings
                    WarningBox { tone: index === 0 ? "warn" : "accent"; lines: [modelData] }
                }
            }
            Text { text: qsTr("Partitions"); visible: backend.hasSource; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; Layout.topMargin: 6 }
            ListView {
                visible: backend.hasSource
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: 120
                clip: true; spacing: 8
                model: backend.partitions
                delegate: Rectangle {
                    width: ListView.view.width
                    height: pcol.implicitHeight + 20
                    radius: Theme.radiusSmall
                    color: Theme.surfaceAlt
                    ColumnLayout {
                        id: pcol
                        anchors.fill: parent; anchors.margins: 10
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "#" + index_ + "  " + typeName; color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.font; Layout.fillWidth: true; elide: Text.ElideRight }
                            Chip { text: fs; tone: fs === "unknown" ? "neutral" : "accent" }
                        }
                        Text { text: qsTr("starts at %1 · %2").arg(start).arg(length); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font }
                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            Chip { text: status; tone: status === "confirmed" ? "good" : status === "damaged" ? "bad" : "warn"; glyph: status === "confirmed" ? "✓" : "!" }
                            Chip { text: qsTr("confidence %1").arg(confidence); tone: Theme.confidenceTone(confidence) }
                        }
                        Repeater { model: warnings; Text { text: "⚠ " + modelData; color: Theme.warn; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true } }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: parent.count === 0
                    text: qsTr("No partition table found")
                    color: Theme.textFaint; font.pixelSize: 13; font.family: Theme.font
                }
            }
            RowLayout {
                visible: backend.hasSource
                Layout.fillWidth: true
                SecondaryButton { text: qsTr("Close source"); onClicked: backend.closeSource() }
                Item { Layout.fillWidth: true }
                PrimaryButton { text: qsTr("Recover files →"); onClicked: page.navigate(2) }
            }
            Item { Layout.fillHeight: true; visible: !backend.hasSource }
        }
    }
}

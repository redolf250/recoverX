import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    clip: true

    component SettingRow: RowLayout {
        property string title: ""
        property string hint: ""
        default property alias control: slot.data
        Layout.fillWidth: true
        spacing: 16
        ColumnLayout {
            Layout.fillWidth: true; spacing: 1
            Text { text: title; color: Theme.text; font.pixelSize: 14; font.family: Theme.font }
            Text { visible: hint !== ""; text: hint; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        }
        RowLayout { id: slot }
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap
        Item { Layout.preferredHeight: 4 }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop
                SectionTitle { title: qsTr("Appearance") }
                SettingRow {
                    title: qsTr("Theme")
                    hint: qsTr("Dark is the default.")
                    SecondaryButton { text: qsTr("Dark"); onClicked: backend.theme = "dark"; font.weight: backend.theme === "dark" ? Font.Bold : Font.Normal }
                    SecondaryButton { text: qsTr("Light"); onClicked: backend.theme = "light"; font.weight: backend.theme === "light" ? Font.Bold : Font.Normal }
                }
            }
            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop
                SectionTitle { title: qsTr("Imaging a damaged drive"); subtitle: qsTr("Conservative defaults protect failing hardware.") }
                SettingRow {
                    title: qsTr("Retries per unreadable sector")
                    hint: qsTr("0 disables retries. More retries can wear a failing drive.")
                    AppSpinBox { from: 0; to: 10; value: backend.retries; editable: true; onValueModified: backend.retries = value; Accessible.name: qsTr("Retries") }
                }
                SettingRow {
                    title: qsTr("Read healthy areas first")
                    hint: qsTr("Failing areas are revisited only after everything readable is saved.")
                    AppSwitch { checked: backend.healthyFirst; onToggled: backend.healthyFirst = checked; Accessible.name: qsTr("Healthy areas first") }
                }
                SettingRow {
                    title: qsTr("Block size (KiB)")
                    hint: qsTr("Smaller blocks localise errors better.")
                    AppSpinBox { from: 4; to: 65536; stepSize: 64; value: backend.blockSizeKiB; editable: true; onValueModified: backend.blockSizeKiB = value; Accessible.name: qsTr("Block size") }
                }
                SettingRow {
                    title: qsTr("Stop after N consecutive failures")
                    hint: qsTr("0 = never stop. Stopping protects a deteriorating drive.")
                    AppSpinBox { from: 0; to: 100000; stepSize: 10; value: backend.maxConsecutive; editable: true; onValueModified: backend.maxConsecutive = value; Accessible.name: qsTr("Consecutive failure limit") }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            SectionTitle { title: qsTr("File carving"); subtitle: qsTr("How closely RecoverX looks for file signatures.") }
            SettingRow {
                title: qsTr("Header alignment (bytes)")
                hint: qsTr("512 matches normal disk layout and is fast. 1 checks every byte and is much slower, but finds files that are not sector-aligned.")
                AppComboBox {
                    model: [1, 512, 4096]
                    currentIndex: backend.alignment === 1 ? 0 : backend.alignment === 4096 ? 2 : 1
                    onActivated: backend.alignment = model[currentIndex]
                    Accessible.name: qsTr("Alignment")
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            SectionTitle { title: qsTr("Support matrix"); subtitle: qsTr("What RecoverX can and cannot do in this version.") }
            Repeater {
                model: backend.supportMatrix()
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: mrow.implicitHeight + 16
                    color: index % 2 === 0 ? Theme.surfaceAlt : "transparent"
                    radius: 4
                    RowLayout {
                        id: mrow
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                        spacing: 12
                        Text { text: modelData.area; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font; Layout.preferredWidth: 90 }
                        Text { text: modelData.item; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; Layout.preferredWidth: 210 }
                        Chip {
                            Layout.preferredWidth: 150
                            text: modelData.support
                            tone: modelData.support === "Full" || modelData.support === "Metadata recovery" || modelData.support === "Validated" || modelData.support === "Read and write" ? "good"
                                  : modelData.support === "Identification only" ? "warn" : "bad"
                            glyph: tone === "good" ? "✓" : tone === "warn" ? "~" : "✕"
                        }
                        Text { text: modelData.notes; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            Layout.bottomMargin: 24
            SectionTitle { title: qsTr("About and privacy") }
            InfoRow { label: qsTr("Version"); value: backend.engineVersion }
            InfoRow { label: qsTr("Signature pack"); value: backend.signaturePack }
            WarningBox {
                tone: "good"
                title: qsTr("Everything stays on this computer")
                lines: [qsTr("RecoverX does not upload file names, contents, hashes or reports, and has no telemetry. Software read-only access is not equivalent to a hardware write blocker.")]
            }
        }
    }
}

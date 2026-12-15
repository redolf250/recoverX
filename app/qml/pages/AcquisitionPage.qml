import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

ScrollView {
    id: page
    signal navigate(int index)
    contentWidth: availableWidth
    clip: true
    property url imageFile: ""

    FileDialog {
        id: saveDialog
        title: qsTr("Save the disk image as…")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Raw disk image (*.img)")]
        defaultSuffix: "img"
        onAccepted: page.imageFile = selectedFile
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
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                SectionTitle { title: qsTr("Create an image"); subtitle: qsTr("Copies every readable sector into a file. Later recovery then works on the copy, not on the original.") }
                InfoRow { label: qsTr("Source"); value: backend.hasSource ? backend.sourceName + "  (" + backend.sourceSizeText + ")" : qsTr("none selected") }
                RowLayout {
                    Layout.fillWidth: true
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 38; radius: Theme.radiusSmall
                        color: Theme.surfaceAlt; border.color: Theme.border
                        Text {
                            anchors.fill: parent; anchors.leftMargin: 12; verticalAlignment: Text.AlignVCenter
                            text: page.imageFile.toString() === "" ? qsTr("Choose where to save the image") : decodeURIComponent(page.imageFile.toString().replace("file:///", ""))
                            color: page.imageFile.toString() === "" ? Theme.textFaint : Theme.text
                            font.pixelSize: 13; font.family: Theme.mono; elide: Text.ElideMiddle
                        }
                    }
                    SecondaryButton { text: qsTr("Browse…"); onClicked: saveDialog.open() }
                }
                WarningBox {
                    tone: "accent"
                    title: qsTr("Damaged drives")
                    lines: [qsTr("Healthy areas are read first. Failing areas get a limited number of retries (%1) and are then marked unreadable, so the drive is not stressed. Change this in Settings.").arg(backend.retries)]
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Chip { text: qsTr("block %1 KiB").arg(backend.blockSizeKiB); tone: "neutral" }
                    Chip { text: qsTr("retries %1").arg(backend.retries); tone: "neutral" }
                    Chip { text: backend.healthyFirst ? qsTr("healthy areas first") : qsTr("in order"); tone: "neutral" }
                    Chip { visible: backend.maxConsecutive > 0; text: qsTr("stop after %1 failures in a row").arg(backend.maxConsecutive); tone: "warn" }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    PrimaryButton {
                        text: backend.acqRunning ? qsTr("Imaging…") : qsTr("Start imaging")
                        enabled: backend.hasSource && page.imageFile.toString() !== "" && !backend.busy
                        onClicked: backend.startAcquisition(page.imageFile)
                    }
                }
                Text {
                    visible: page.imageFile.toString() !== "" && backend.hasSource
                    text: qsTr("If the image file and its .rxmap map already exist, imaging resumes and never rewrites ranges that were already read.")
                    color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: Theme.gap
                ProgressPanel {
                    Layout.fillWidth: true
                    visible: backend.acqRunning
                    phase: qsTr("Imaging")
                    value: backend.acqProgress
                    detail: qsTr("%1 read · %2").arg(backend.acqAcquired).arg(backend.acqSpeed)
                    onCancelRequested: backend.cancel()
                }
                Card {
                    Layout.fillWidth: true
                    SectionTitle { title: qsTr("Result") }
                    Text {
                        visible: backend.acqStatus === ""
                        text: qsTr("No image created in this session.")
                        color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font
                    }
                    ColumnLayout {
                        visible: backend.acqStatus !== ""
                        Layout.fillWidth: true
                        spacing: 8
                        RowLayout {
                            Chip {
                                text: backend.acqStatus
                                tone: backend.acqStatus === "complete" ? "good" : backend.acqStatus === "completed_with_errors" ? "warn" : backend.acqStatus === "Running" ? "accent" : "bad"
                                glyph: backend.acqStatus === "complete" ? "✓" : "!"
                            }
                        }
                        InfoRow { label: qsTr("Read"); value: backend.acqAcquired }
                        InfoRow { label: qsTr("Unreadable"); value: backend.acqUnreadable === "" ? "0 B" : backend.acqUnreadable }
                        InfoRow { label: qsTr("Retries used"); value: String(backend.acqRetriesUsed) }
                        InfoRow { label: qsTr("SHA-256"); value: backend.acqHash === "" ? "—" : backend.acqHash; mono: true }
                        Text {
                            visible: backend.acqHash !== ""
                            text: qsTr("The hash covers the image file. Unreadable ranges are stored as zeros in the file but are listed in the map and in this log; they are never treated as real data.")
                            color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            SecondaryButton { text: qsTr("Verify image"); enabled: backend.acqHash !== ""; onClicked: backend.verifyAcquired() }
                            SecondaryButton { text: qsTr("Show folder"); enabled: backend.acqImagePath !== ""; onClicked: backend.openFolder(backend.acqImagePath) }
                            Item { Layout.fillWidth: true }
                            PrimaryButton {
                                text: qsTr("Use image as source")
                                enabled: backend.acqStatus === "complete" || backend.acqStatus === "completed_with_errors"
                                onClicked: { if (backend.useAcquiredImage()) page.navigate(2) }
                            }
                        }
                    }
                }
                Card {
                    Layout.fillWidth: true
                    visible: backend.acqMessages.length > 0
                    SectionTitle { title: qsTr("Log"); subtitle: qsTr("Exact offsets, lengths and error codes") }
                    Repeater {
                        model: backend.acqMessages
                        Text { text: "• " + modelData; color: modelData.indexOf("FAILED") >= 0 ? Theme.bad : Theme.text; font.pixelSize: 12; font.family: Theme.mono; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
                    }
                }
            }
        }
        Item { Layout.preferredHeight: 20 }
    }
}

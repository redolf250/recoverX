import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: page
    signal navigate(int index)
    property url dest: ""
    property int step: startStep
    property bool startedHere: false
    property bool useFs: true
    property bool useCarve: true
    property bool useLost: false
    property bool useRecon: false
    property bool useAllocated: true
    property var chosenTypes: []        // empty = all supported types
    property bool confirmed: false
    property var destCheck: ({ ok: false, error: "", warnings: [] })

    readonly property var allTypes: [
        { id: "jpeg", label: "JPEG" }, { id: "png", label: "PNG" }, { id: "pdf", label: "PDF" },
        { id: "zip", label: "ZIP / Office" }, { id: "mp4", label: "MP4" }
    ]
    readonly property bool forensicBlocked: backend.mode === "forensic" && backend.hasSource && backend.sourceKind !== "disk image" && backend.sourceKind !== "partial disk image"
    readonly property bool canStart: backend.hasSource && !backend.busy && !forensicBlocked && (useFs || useCarve || useLost) && confirmed

    function validate() { destCheck = dest.toString() === "" ? ({ ok: false, error: "", warnings: [] }) : backend.checkDestination(dest) }
    onDestChanged: validate()

    FolderDialog {
        id: folderDialog
        title: qsTr("Choose where recovered files will be saved")
        onAccepted: page.dest = selectedFolder
    }
    Connections {
        target: backend
        function onScanFinished() { if (page.startedHere) { page.startedHere = false; page.step = 0; page.navigate(4) } }
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: parent.width
            spacing: Theme.gap

            // stepper
            RowLayout {
                Layout.leftMargin: 28; Layout.rightMargin: 28; Layout.topMargin: 4
                spacing: 8
                Repeater {
                    model: [qsTr("Source"), qsTr("What to look for"), qsTr("Save & start")]
                    RowLayout {
                        spacing: 8
                        Rectangle {
                            width: 26; height: 26; radius: 13
                            color: page.step >= index ? Theme.accent : Theme.surfaceAlt
                            border.color: page.step >= index ? Theme.accent : Theme.border
                            Text { anchors.centerIn: parent; text: page.step > index ? "✓" : index + 1; color: page.step >= index ? Theme.accentText : Theme.textDim; font.pixelSize: 12; font.weight: Font.Bold; font.family: Theme.font }
                        }
                        Text { text: modelData; color: page.step === index ? Theme.text : Theme.textDim; font.pixelSize: 14; font.family: Theme.font; font.weight: page.step === index ? Font.DemiBold : Font.Normal }
                        Rectangle { visible: index < 2; width: 40; height: 1; color: Theme.border }
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28; Layout.rightMargin: 28
                Layout.preferredHeight: children[page.step].implicitHeight
                currentIndex: page.step

                // ---- step 1: source ----
                ColumnLayout {
                    spacing: Theme.gap
                    Card {
                        Layout.fillWidth: true
                        SectionTitle { title: qsTr("1. Choose the source"); subtitle: qsTr("The drive or image to search. It is only ever read.") }
                        RowLayout {
                            visible: backend.hasSource
                            Layout.fillWidth: true
                            spacing: 14
                            Rectangle { width: 46; height: 46; radius: 10; color: Theme.accentSoft; Text { anchors.centerIn: parent; text: "▣"; color: Theme.accent; font.pixelSize: 22 } }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Text { text: backend.sourceName; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; font.family: Theme.font }
                                Text { text: backend.sourceKind + " · " + backend.sourceSizeText; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
                                Text { text: backend.partitionSummary; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
                            }
                            SecondaryButton { text: qsTr("Change…"); onClicked: page.navigate(1) }
                        }
                        Text {
                            visible: !backend.hasSource
                            text: qsTr("No source selected. Open a disk image, or choose a drive on the Devices page.")
                            color: Theme.textDim; font.pixelSize: 14; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                        SecondaryButton { visible: !backend.hasSource; text: qsTr("Go to Devices"); onClicked: page.navigate(1) }
                        Repeater { model: backend.sourceWarnings; WarningBox { tone: index === 0 ? "warn" : "accent"; lines: [modelData] } }
                        WarningBox {
                            tone: "bad"
                            visible: page.forensicBlocked
                            title: qsTr("Forensic Mode examines an image, not a live device")
                            lines: [qsTr("Create an image of this device on the Acquisition page first, then open that image. This keeps the original untouched and lets the image be verified by hash.")]
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        PrimaryButton { text: qsTr("Next →"); enabled: backend.hasSource; onClicked: page.step = 1 }
                    }
                }

                // ---- step 2: methods ----
                ColumnLayout {
                    spacing: Theme.gap
                    Card {
                        Layout.fillWidth: true
                        SectionTitle { title: qsTr("2. What should RecoverX look for?"); subtitle: qsTr("The recommended combination finds the most files with the most information.") }

                        Repeater {
                            model: [
                                { k: "fs", t: qsTr("Deleted and existing files (names and folders)"), d: qsTr("Reads the filesystem records. Best results; keeps original names and folders. Available for FAT32.") },
                                { k: "carve", t: qsTr("Search for files by their contents (carving)"), d: qsTr("Finds JPEG, PNG, PDF, ZIP/Office and MP4 files even when the filesystem is gone. Names are not recoverable this way.") },
                                { k: "lost", t: qsTr("Search for lost partitions"), d: qsTr("Looks for volumes the partition table no longer lists. Slower; results are candidates, not confirmed.") },
                                { k: "recon", t: qsTr("Try to reconstruct split files (experimental)"), d: qsTr("Joins PNG and uncompressed ZIP files stored in two pieces, and only when the file's own checksums prove the join. Ambiguous or unverifiable cases are reported as such, never guessed.") }
                            ]
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: r.implicitHeight + 24
                                radius: Theme.radiusSmall
                                color: Theme.surfaceAlt
                                border.color: sw.checked ? Theme.accent : Theme.border
                                RowLayout {
                                    id: r
                                    anchors.fill: parent; anchors.margins: 12
                                    spacing: 12
                                    AppSwitch {
                                        id: sw
                                        checked: modelData.k === "fs" ? page.useFs : modelData.k === "carve" ? page.useCarve : modelData.k === "recon" ? page.useRecon : page.useLost
                                        onToggled: { if (modelData.k === "fs") page.useFs = checked; else if (modelData.k === "carve") page.useCarve = checked; else if (modelData.k === "recon") page.useRecon = checked; else page.useLost = checked }
                                        Accessible.name: modelData.t
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 2
                                        Text { text: modelData.t; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                        Text { text: modelData.d; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                    }
                                }
                            }
                        }

                        Text { visible: page.useCarve; text: qsTr("File types to carve"); color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; Layout.topMargin: 6 }
                        Flow {
                            visible: page.useCarve
                            Layout.fillWidth: true; spacing: 8
                            Repeater {
                                model: page.allTypes
                                Rectangle {
                                    readonly property bool on: page.chosenTypes.length === 0 || page.chosenTypes.indexOf(modelData.id) >= 0
                                    width: lbl.implicitWidth + 28; height: 32; radius: 16
                                    color: on ? Theme.accentSoft : "transparent"
                                    border.color: on ? Theme.accent : Theme.border
                                    Accessible.role: Accessible.CheckBox
                                    Accessible.name: modelData.label
                                    Accessible.checked: on
                                    Text { id: lbl; anchors.centerIn: parent; text: (on ? "✓ " : "") + modelData.label; color: on ? Theme.accent : Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            var cur = page.chosenTypes.length === 0 ? page.allTypes.map(function (t) { return t.id }) : page.chosenTypes.slice()
                                            var i = cur.indexOf(modelData.id)
                                            if (i >= 0) cur.splice(i, 1); else cur.push(modelData.id)
                                            page.chosenTypes = (cur.length === page.allTypes.length || cur.length === 0) ? [] : cur
                                        }
                                    }
                                }
                            }
                        }
                        AppCheckBox {
                            id: allocCb
                            text: qsTr("Also list files that still exist (not only deleted ones)")
                            checked: page.useAllocated
                            onToggled: page.useAllocated = checked
                            font.family: Theme.font; font.pixelSize: 13
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        SecondaryButton { text: qsTr("← Back"); onClicked: page.step = 0 }
                        Item { Layout.fillWidth: true }
                        PrimaryButton { text: qsTr("Next →"); enabled: page.useFs || page.useCarve || page.useLost; onClicked: page.step = 2 }
                    }
                }

                // ---- step 3: destination, confirmation, start ----
                ColumnLayout {
                    spacing: Theme.gap
                    Card {
                        Layout.fillWidth: true
                        SectionTitle { title: qsTr("3. Where should recovered files be saved?"); subtitle: qsTr("Choose a folder on a DIFFERENT drive than the source. Nothing is written until you recover files from the results.") }
                        RowLayout {
                            Layout.fillWidth: true
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 38; radius: Theme.radiusSmall
                                color: Theme.surfaceAlt; border.color: page.destCheck.ok ? Theme.good : page.dest.toString() === "" ? Theme.border : Theme.bad
                                Text {
                                    anchors.fill: parent; anchors.leftMargin: 12; verticalAlignment: Text.AlignVCenter
                                    text: page.dest.toString() === "" ? qsTr("No folder chosen (you can pick one later)") : decodeURIComponent(page.dest.toString().replace("file:///", ""))
                                    color: page.dest.toString() === "" ? Theme.textFaint : Theme.text; font.pixelSize: 13; font.family: Theme.mono; elide: Text.ElideMiddle
                                }
                            }
                            SecondaryButton { text: qsTr("Browse…"); onClicked: folderDialog.open() }
                        }
                        WarningBox { tone: "bad"; title: page.destCheck.error; visible: page.destCheck.error !== "" }
                        Repeater { model: page.destCheck.warnings; WarningBox { tone: "warn"; lines: [modelData] } }
                    }
                    Card {
                        Layout.fillWidth: true
                        SectionTitle { title: qsTr("Review") }
                        InfoRow { label: qsTr("Reads from"); value: backend.sourceName + "  (" + backend.sourceKind + ")" }
                        InfoRow { label: qsTr("Writes to"); value: qsTr("Nothing during the scan. Recovered files only go to the folder you choose, after you select them.") }
                        InfoRow { label: qsTr("Methods"); value: [page.useFs ? qsTr("filesystem records") : "", page.useCarve ? qsTr("content carving") : "", page.useLost ? qsTr("lost-partition search") : "", page.useRecon && page.useCarve ? qsTr("split-file reconstruction (experimental)") : ""].filter(function (s) { return s !== "" }).join(", ") }
                        AppCheckBox {
                            id: confirmCb
                            text: qsTr("I understand that the source will only be read and recovered files must be saved to a different drive.")
                            checked: page.confirmed
                            onToggled: page.confirmed = checked
                            font.family: Theme.font; font.pixelSize: 13
                        }
                    }
                    ProgressPanel {
                        visible: backend.busy
                        Layout.fillWidth: true
                        phase: backend.phase === "" ? qsTr("Scanning") : qsTr("Scanning — %1").arg(backend.phase)
                        value: backend.progress
                        indeterminate: backend.progress <= 0.0
                        detail: qsTr("The source is only being read. You can cancel safely at any time.")
                        onCancelRequested: backend.cancel()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        SecondaryButton { text: qsTr("← Back"); enabled: !backend.busy; onClicked: page.step = 1 }
                        Item { Layout.fillWidth: true }
                        PrimaryButton {
                            text: qsTr("Start scan")
                            enabled: page.canStart
                            onClicked: { page.startedHere = true; backend.startScan({ filesystems: page.useFs, partitions: true, carving: page.useCarve, lost: page.useLost, reconstruct: page.useRecon && page.useCarve, allocated: page.useAllocated, types: page.chosenTypes }) }
                        }
                    }
                    Item { Layout.preferredHeight: 20 }
                }
            }
        }
    }
}

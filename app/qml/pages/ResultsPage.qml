import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: page
    property url dest: ""
    property int current: -1
    property var detail: ({})
    property var pv: ({})
    property var destCheck: ({ ok: false, error: "", warnings: [] })
    property var lastResult: null
    property var typeChoices: [""]
    readonly property var proxy: backend.findings

    function refreshDetail() {
        if (current < 0 || current >= proxy.count) { detail = ({}); pv = ({}); return }
        detail = backend.finding(current)
        pv = backend.preview(current)
    }
    function validateDest() { destCheck = dest.toString() === "" ? ({ ok: false, error: "", warnings: [] }) : backend.checkDestination(dest) }
    onDestChanged: validateDest()
    onCurrentChanged: refreshDetail()

    Connections {
        target: backend
        function onScanFinished() { page.current = proxy.count > 0 ? 0 : -1; page.typeChoices = [""].concat(backend.fileTypes()); page.refreshDetail() }
        function onSelectionChanged() { page.validateDest() }
        function onExportFinished(result) { page.lastResult = result; resultPopup.open() }
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Choose where recovered files will be saved")
        onAccepted: page.dest = selectedFolder
    }

    // ---- recover confirmation ----
    Popup {
        id: exportPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 600
        modal: true
        padding: 22
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radius }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Text { text: qsTr("Recover %1 item(s)").arg(backend.selectedCount); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font }
            InfoRow { label: qsTr("Reads from"); value: backend.sourceName }
            InfoRow { label: qsTr("Total size"); value: backend.selectedBytesText }
            Text { text: qsTr("Save to (must be a different drive than the source)"); color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
            RowLayout {
                Layout.fillWidth: true
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 38; radius: Theme.radiusSmall
                    color: Theme.surfaceAlt; border.color: page.destCheck.ok ? Theme.good : page.dest.toString() === "" ? Theme.border : Theme.bad
                    Text {
                        anchors.fill: parent; anchors.leftMargin: 12; verticalAlignment: Text.AlignVCenter
                        text: page.dest.toString() === "" ? qsTr("Choose a folder…") : decodeURIComponent(page.dest.toString().replace("file:///", ""))
                        color: page.dest.toString() === "" ? Theme.textFaint : Theme.text; font.pixelSize: 13; font.family: Theme.mono; elide: Text.ElideMiddle
                    }
                }
                SecondaryButton { text: qsTr("Browse…"); onClicked: folderDialog.open() }
            }
            WarningBox { tone: "bad"; title: page.destCheck.error; visible: page.destCheck.error !== "" }
            Repeater { model: page.destCheck.warnings; WarningBox { tone: "warn"; lines: [modelData] } }
            WarningBox {
                tone: "accent"
                title: qsTr("Files that are not complete")
                visible: backend.selectedCount > 0
                lines: [qsTr("Partial or uncertain files are saved too, and marked in the export manifest. Existing files are never overwritten; name clashes get a number.")]
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Cancel"); onClicked: exportPopup.close() }
                PrimaryButton {
                    text: qsTr("Recover files")
                    enabled: page.destCheck.ok && backend.selectedCount > 0 && !backend.busy
                    onClicked: { exportPopup.close(); backend.exportSelected(page.dest) }
                }
            }
        }
        onOpened: page.validateDest()
    }

    Popup {
        id: resultPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 520
        modal: true
        padding: 22
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radius }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Text {
                text: page.lastResult && page.lastResult.ok ? qsTr("Recovery finished") : qsTr("Recovery did not run")
                color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font
            }
            WarningBox {
                tone: page.lastResult && page.lastResult.ok && page.lastResult.failed === 0 ? "good" : "warn"
                title: page.lastResult ? (page.lastResult.ok ? qsTr("%1 file(s) saved, %2 not complete, %3 failed").arg(page.lastResult.written).arg(page.lastResult.notComplete).arg(page.lastResult.failed) : page.lastResult.error) : ""
                lines: page.lastResult && page.lastResult.manifest ? [qsTr("A manifest with SHA-256 hashes was written next to the files.")] : []
            }
            Repeater { model: page.lastResult ? page.lastResult.errors : []; Text { text: "• " + modelData; color: Theme.bad; font.pixelSize: 12; font.family: Theme.font } }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Open folder"); enabled: page.lastResult && page.lastResult.ok; onClicked: backend.openFolder(page.lastResult.folder) }
                PrimaryButton { text: qsTr("Done"); onClicked: resultPopup.close() }
            }
        }
    }

    // ---- empty state ----
    ColumnLayout {
        visible: !backend.scanDone && !backend.busy
        anchors.centerIn: parent
        spacing: 10
        Text { text: "☰"; color: Theme.textFaint; font.pixelSize: 40; Layout.alignment: Qt.AlignHCenter }
        Text { text: qsTr("No results yet"); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font; Layout.alignment: Qt.AlignHCenter }
        Text { text: qsTr("Run a scan from New Recovery to see recoverable files here."); color: Theme.textDim; font.pixelSize: 14; font.family: Theme.font; Layout.alignment: Qt.AlignHCenter }
    }
    ColumnLayout {
        visible: backend.busy && !backend.scanDone
        anchors.centerIn: parent
        width: 460
        ProgressPanel {
            Layout.fillWidth: true
            phase: qsTr("Working — %1").arg(backend.phase)
            value: backend.progress
            indeterminate: backend.progress <= 0
            onCancelRequested: backend.cancel()
        }
    }

    // ---- results workspace ----
    RowLayout {
        visible: backend.scanDone
        anchors.fill: parent
        anchors.leftMargin: 28; anchors.rightMargin: 28; anchors.bottomMargin: 14
        spacing: Theme.gap

        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: 10

            // summary chips
            Flow {
                Layout.fillWidth: true; spacing: 8
                Chip { text: qsTr("%1 found").arg(backend.totalCount); tone: "accent" }
                Chip { text: qsTr("%1 deleted").arg(backend.summary.deleted); tone: "neutral" }
                Chip { text: qsTr("%1 carved").arg(backend.summary.carved); tone: "neutral" }
                Chip { visible: backend.summary.partial > 0; text: qsTr("%1 partial").arg(backend.summary.partial); tone: "bad"; glyph: "!" }
                Chip { visible: backend.summary.uncertain > 0; text: qsTr("%1 uncertain").arg(backend.summary.uncertain); tone: "warn"; glyph: "?" }
                Chip { visible: backend.summary.skippedRanges > 0; text: qsTr("%1 unreadable range(s) skipped").arg(backend.summary.skippedRanges); tone: "bad"; glyph: "!" }
            }
            Repeater { model: backend.scanWarnings.slice(0, 3); WarningBox { tone: "warn"; lines: [modelData] } }

            // toolbar
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TextField {
                    id: search
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search names and folders…")
                    color: Theme.text; placeholderTextColor: Theme.textFaint
                    font.family: Theme.font; font.pixelSize: 13
                    Accessible.name: qsTr("Search results")
                    background: Rectangle { radius: Theme.radiusSmall; color: Theme.surface; border.color: search.activeFocus ? Theme.accent : Theme.border }
                    onTextChanged: page.proxy.text = text
                }
                AppComboBox {
                    id: typeBox
                    model: page.typeChoices
                    displayText: currentIndex <= 0 ? qsTr("All types") : currentText
                    Layout.preferredWidth: 130
                    font.family: Theme.font; font.pixelSize: 13
                    Accessible.name: qsTr("Filter by type")
                    onActivated: page.proxy.type = currentIndex <= 0 ? "" : currentText
                }
                AppComboBox {
                    id: stateBox
                    model: [qsTr("All completeness"), "complete", "uncertain", "partial", "unvalidated"]
                    Layout.preferredWidth: 150
                    font.family: Theme.font; font.pixelSize: 13
                    Accessible.name: qsTr("Filter by completeness")
                    onActivated: page.proxy.completeness = currentIndex <= 0 ? "" : currentText
                }
                AppComboBox {
                    id: methodBox
                    model: [qsTr("All methods"), "metadata", "carving"]
                    Layout.preferredWidth: 130
                    font.family: Theme.font; font.pixelSize: 13
                    Accessible.name: qsTr("Filter by method")
                    onActivated: page.proxy.method = currentIndex <= 0 ? "" : currentText
                }
                AppComboBox {
                    id: sortBox
                    model: ["offset", "name", "size", "type", "confidence", "status"]
                    Layout.preferredWidth: 120
                    font.family: Theme.font; font.pixelSize: 13
                    displayText: qsTr("Sort: %1").arg(currentText)
                    Accessible.name: qsTr("Sort by")
                    onActivated: page.proxy.sortKey = currentText
                }
                SecondaryButton { text: page.proxy.ascending ? "↑" : "↓"; implicitWidth: 40; leftPadding: 8; rightPadding: 8; Accessible.name: qsTr("Toggle sort direction"); onClicked: page.proxy.ascending = !page.proxy.ascending }
            }

            // table
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                radius: Theme.radius
                color: Theme.surface
                border.color: Theme.border
                clip: true
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 34
                        color: Theme.surfaceAlt
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                            spacing: 10
                            AppCheckBox {
                                id: allBox
                                Layout.preferredWidth: 24
                                checked: backend.selectedCount > 0 && backend.selectedCount >= page.proxy.count
                                onClicked: backend.selectVisible(checked)
                                Accessible.name: qsTr("Select all visible")
                            }
                            Text { text: qsTr("Name"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font; Layout.fillWidth: true }
                            Text { text: qsTr("Type"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font; Layout.preferredWidth: 56 }
                            Text { text: qsTr("Size"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font; Layout.preferredWidth: 78; horizontalAlignment: Text.AlignRight }
                            Text { text: qsTr("Status"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font; Layout.preferredWidth: 104 }
                            Text { text: qsTr("Confidence"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font; Layout.preferredWidth: 96 }
                        }
                    }
                    ListView {
                        id: table
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        model: page.proxy
                        currentIndex: page.current
                        reuseItems: true
                        ScrollBar.vertical: ScrollBar { }
                        delegate: Rectangle {
                            width: ListView.view.width
                            height: 44
                            color: ListView.isCurrentItem ? Theme.accentSoft : rowMa.containsMouse ? Theme.hover : "transparent"
                            Accessible.role: Accessible.ListItem
                            Accessible.name: fullPath + ", " + completeness + ", " + sizeText
                            MouseArea { id: rowMa; anchors.fill: parent; hoverEnabled: true; onClicked: page.current = index }
                            RowLayout {
                                anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14
                                spacing: 10
                                AppCheckBox {
                                    Layout.preferredWidth: 24
                                    checked: selected
                                    onToggled: backend.toggle(index)
                                    Accessible.name: qsTr("Select %1").arg(name)
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 0
                                    Text { text: name; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true }
                                    Text {
                                        text: [path, nameOriginal ? "" : qsTr("name inferred"), state, "@" + offset].filter(function (x) { return x !== "" }).join("  ·  ")
                                        color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true
                                    }
                                }
                                Text { text: fileType === "" ? "—" : fileType; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.mono; Layout.preferredWidth: 56 }
                                Text { text: sizeText; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; Layout.preferredWidth: 78; horizontalAlignment: Text.AlignRight }
                                Chip { Layout.preferredWidth: 104; text: completeness; tone: Theme.completenessTone(completeness); glyph: Theme.completenessGlyph(completeness) }
                                Chip { Layout.preferredWidth: 96; text: confidence; tone: Theme.confidenceTone(confidence); glyph: Theme.confidenceGlyph(confidence) }
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.border; opacity: 0.5 }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: table.count === 0
                            text: qsTr("No items match the filters")
                            color: Theme.textFaint; font.pixelSize: 14; font.family: Theme.font
                        }
                    }
                }
            }

            // action bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Text { text: qsTr("%1 selected · %2").arg(backend.selectedCount).arg(backend.selectedBytesText); color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
                SecondaryButton { text: qsTr("Clear selection"); enabled: backend.selectedCount > 0; onClicked: backend.clearSelection() }
                Item { Layout.fillWidth: true }
                Text { text: qsTr("Showing %1 of %2").arg(page.proxy.count).arg(backend.totalCount); color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font }
                PrimaryButton { text: qsTr("Recover selected…"); enabled: backend.selectedCount > 0 && !backend.busy; onClicked: exportPopup.open() }
            }
        }

        // ---- detail panel ----
        Card {
            Layout.preferredWidth: 340
            Layout.fillHeight: true
            visible: true
            padding: 16
            Text { visible: page.current < 0; text: qsTr("Select an item to see details and a safe preview."); color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            ScrollView {
                visible: page.current >= 0
                Layout.fillWidth: true; Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true
                ColumnLayout {
                    width: parent.width
                    spacing: 10
                    Text { text: page.detail.name || ""; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold; font.family: Theme.font; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        Chip { text: page.detail.completeness || ""; tone: Theme.completenessTone(page.detail.completeness); glyph: Theme.completenessGlyph(page.detail.completeness) }
                        Chip { text: qsTr("confidence %1").arg(page.detail.confidence || ""); tone: Theme.confidenceTone(page.detail.confidence) }
                        Chip { text: page.detail.method || ""; tone: "neutral" }
                        Chip { visible: page.detail.nameOriginal === false; text: qsTr("name inferred"); tone: "warn"; glyph: "?" }
                        Chip { visible: page.detail.containedIn > 0; text: qsTr("nested in #%1").arg(page.detail.containedIn); tone: "neutral" }
                        Chip { visible: page.detail.duplicateOf > 0; text: qsTr("duplicate of #%1").arg(page.detail.duplicateOf); tone: "neutral" }
                    }
                    // safe preview: inert content only
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: pvCol.implicitHeight + 20
                        radius: Theme.radiusSmall
                        color: Theme.surfaceAlt
                        ColumnLayout {
                            id: pvCol
                            anchors.fill: parent; anchors.margins: 10
                            spacing: 6
                            Text { text: qsTr("PREVIEW (read-only, never executed)"); color: Theme.textFaint; font.pixelSize: 10; font.weight: Font.Bold; font.letterSpacing: 0.8; font.family: Theme.font }
                            Text { text: page.pv.summary || ""; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            Text {
                                visible: (page.pv.kind === "text") && (page.pv.text || "") !== ""
                                text: (page.pv.text || "").substring(0, 400)
                                color: Theme.text; font.pixelSize: 12; font.family: Theme.mono; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true; textFormat: Text.PlainText
                            }
                            Text {
                                visible: page.pv.kind !== "text"
                                text: (page.pv.hex || "").split("\n").slice(0, 6).join("\n")
                                color: Theme.textDim; font.pixelSize: 11; font.family: Theme.mono; Layout.fillWidth: true; wrapMode: Text.NoWrap; elide: Text.ElideRight
                            }
                        }
                    }
                    InfoRow { label: qsTr("Path"); value: page.detail.fullPath || "" }
                    InfoRow { label: qsTr("Size"); value: page.detail.sizeText || "" }
                    InfoRow { label: qsTr("State"); value: page.detail.state || "" }
                    InfoRow { label: qsTr("Found by"); value: page.detail.scanMethod || "" }
                    InfoRow { label: qsTr("Source offset"); value: String(page.detail.offset) }
                    InfoRow { visible: (page.detail.modified || "") !== ""; label: qsTr("Modified"); value: page.detail.modified || "" }
                    InfoRow { visible: (page.detail.rationale || "") !== ""; label: qsTr("Why this confidence"); value: page.detail.rationale || "" }
                    Repeater { model: page.detail.warnings || []; WarningBox { tone: "warn"; lines: [modelData] } }
                    Text { text: qsTr("Where the bytes come from"); color: Theme.textDim; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: Theme.font }
                    Repeater { model: page.detail.extents || []; Text { text: modelData; color: Theme.textDim; font.pixelSize: 11; font.family: Theme.mono } }
                }
            }
        }
    }
}

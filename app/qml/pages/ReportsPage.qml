import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    clip: true
    property string pendingFormat: "pdf"
    property var preview: ({})
    property var result: null
    readonly property bool hasSession: preview !== undefined && preview.id !== undefined

    function refresh() { preview = backend.reportPreview() }
    Component.onCompleted: refresh()
    Connections { target: backend; function onSessionChanged() { page.refresh() } }

    FileDialog {
        id: saveDialog
        fileMode: FileDialog.SaveFile
        title: qsTr("Save report as…")
        nameFilters: page.pendingFormat === "pdf" ? [qsTr("PDF report (*.pdf)")] : page.pendingFormat === "json" ? [qsTr("JSON report (*.json)")] : [qsTr("CSV findings (*.csv)")]
        defaultSuffix: page.pendingFormat
        onAccepted: { page.result = backend.exportReport(page.pendingFormat, selectedFile); page.refresh() }
    }
    function save(fmt) { pendingFormat = fmt; saveDialog.open() }

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap
        Item { Layout.preferredHeight: 4 }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 3
                Layout.alignment: Qt.AlignTop
                SectionTitle {
                    title: qsTr("Report")
                    subtitle: page.hasSession ? qsTr("For session %1").arg((page.preview.id || "")) : qsTr("Open a source or select a session on the Investigations page first.")
                }
                ColumnLayout {
                    visible: page.hasSession
                    Layout.fillWidth: true
                    spacing: 8
                    Flow {
                        Layout.fillWidth: true; spacing: 8
                        Chip { text: (page.preview.mode || ""); tone: (page.preview.mode || "") === "forensic" ? "warn" : "neutral"; glyph: (page.preview.mode || "") === "forensic" ? "⚖" : "" }
                        Chip { text: (page.preview.status || ""); tone: "neutral" }
                        Chip { text: qsTr("%1 findings").arg((page.preview.findings || 0)); tone: "accent" }
                        Chip { text: qsTr("%1 exported files").arg((page.preview.exports || 0)); tone: "neutral" }
                        Chip { text: qsTr("%1 images").arg((page.preview.acquisitions || 0)); tone: "neutral" }
                        Chip { text: qsTr("%1 audit events").arg((page.preview.auditEvents || 0)); tone: "neutral" }
                        Chip {
                            text: (page.preview.chainIntact !== false) ? qsTr("audit chain intact") : qsTr("audit chain BROKEN")
                            tone: (page.preview.chainIntact !== false) ? "good" : "bad"
                            glyph: (page.preview.chainIntact !== false) ? "✓" : "✕"
                        }
                    }
                    WarningBox {
                        tone: "bad"
                        title: qsTr("The audit trail of this session has been altered")
                        lines: [qsTr("The report will say so. Treat the results as unverified.")]
                        visible: !(page.preview.chainIntact !== false)
                    }
                    Text { text: qsTr("Choose a format"); color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; Layout.topMargin: 6 }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        Repeater {
                            model: [
                                { f: "pdf", t: qsTr("PDF report"), d: qsTr("For people: case details, source, imaging, methods, findings, recovered files, audit trail, limitations."), primary: true },
                                { f: "json", t: qsTr("JSON"), d: qsTr("Everything, for tools. Stable keys, schema recoverx.report/1."), primary: false },
                                { f: "csv", t: qsTr("CSV findings"), d: qsTr("One row per finding, for spreadsheets. Dangerous cells are neutralised."), primary: false }
                            ]
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredWidth: 1
                                Layout.preferredHeight: fcol.implicitHeight + 28
                                radius: Theme.radiusSmall
                                color: fma.containsMouse ? Theme.hover : Theme.surfaceAlt
                                border.color: modelData.primary ? Theme.accent : Theme.border
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Save %1").arg(modelData.t)
                                ColumnLayout {
                                    id: fcol
                                    anchors.fill: parent; anchors.margins: 14
                                    spacing: 4
                                    Text { text: modelData.t; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold; font.family: Theme.font }
                                    Text { text: modelData.d; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                    Text { text: qsTr("Save…"); color: Theme.accent; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.font; Layout.topMargin: 4 }
                                }
                                MouseArea { id: fma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.save(modelData.f) }
                            }
                        }
                    }
                }
                Card {
                    visible: page.result !== null
                    Layout.fillWidth: true
                    raised: true
                    Layout.topMargin: 6
                    Text {
                        text: page.result && page.result.ok ? qsTr("Report saved") : qsTr("Report not saved")
                        color: page.result && page.result.ok ? Theme.good : Theme.bad
                        font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font
                    }
                    InfoRow { visible: page.result && page.result.ok; label: qsTr("File"); value: page.result && page.result.path ? page.result.path : ""; mono: true }
                    InfoRow { visible: page.result && page.result.ok; label: qsTr("SHA-256"); value: page.result && page.result.sha256 ? page.result.sha256 : ""; mono: true }
                    Text { visible: page.result && !page.result.ok; text: page.result && page.result.error ? page.result.error : ""; color: Theme.bad; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    Text { visible: page.result && page.result.ok; text: qsTr("The report's hash was added to the audit trail. Existing files are never overwritten."); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    SecondaryButton { visible: page.result && page.result.ok; text: qsTr("Show folder"); onClicked: backend.openFolder(page.result.path) }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 2
                Layout.alignment: Qt.AlignTop
                spacing: Theme.gap
                Card {
                    Layout.fillWidth: true
                    SectionTitle { title: qsTr("How to read the report"); subtitle: qsTr("Every value says where it came from.") }
                    Repeater {
                        model: [
                            { t: "user-entered", d: qsTr("Typed by the examiner: case, evidence, notes."), tone: "accent" },
                            { t: "observed", d: qsTr("Measured or recorded by the tool: hashes, sizes, error offsets, times."), tone: "good" },
                            { t: "derived", d: qsTr("Computed from observed values: coverage, counts."), tone: "neutral" },
                            { t: "inferred", d: qsTr("A best-effort conclusion that may be wrong: reconstructed names, confidence."), tone: "warn" }
                        ]
                        RowLayout {
                            Layout.fillWidth: true; spacing: 10
                            Chip { Layout.preferredWidth: 100; text: modelData.t; tone: modelData.tone }
                            Text { text: modelData.d; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                        }
                    }
                }
                Card {
                    Layout.fillWidth: true
                    SectionTitle { title: qsTr("Honest limits") }
                    Repeater {
                        model: [
                            qsTr("A hash proves identical bytes for its scope, not that the data is complete or true."),
                            qsTr("Software read-only is not a hardware write blocker."),
                            qsTr("Confidence labels are estimates, not probabilities."),
                            qsTr("A report cannot guarantee admissibility.")
                        ]
                        RowLayout {
                            Layout.fillWidth: true; spacing: 10
                            Text { text: "•"; color: Theme.accent; font.pixelSize: 16; Layout.alignment: Qt.AlignTop }
                            Text { text: modelData; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                        }
                    }
                }
            }
        }
        Item { Layout.preferredHeight: 20 }
    }
}

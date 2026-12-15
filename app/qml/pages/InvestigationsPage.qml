import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: page
    signal navigate(int index)
    property string deleteError: ""
    readonly property var info: backend.sessionInfo
    readonly property bool hasInfo: info !== undefined && info.id !== undefined

    function originTone(o) { return o === "user" ? "accent" : o === "inferred" ? "warn" : "neutral" }

    Popup {
        id: deleteConfirm
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 480
        modal: true
        padding: 22
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radius }
        ColumnLayout {
            width: parent.width
            spacing: 12
            Text { text: qsTr("Delete this session?"); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font }
            Text {
                text: qsTr("This removes the session record, its scan results and audit trail from RecoverX. It does not delete recovered files or disk images. This cannot be undone.")
                color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            WarningBox { tone: "bad"; title: page.deleteError; visible: page.deleteError !== "" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                SecondaryButton { text: qsTr("Keep session"); onClicked: deleteConfirm.close() }
                PrimaryButton {
                    text: qsTr("Delete")
                    onClicked: {
                        page.deleteError = backend.deleteSession((page.info.id || ""))
                        if (page.deleteError === "") deleteConfirm.close()
                    }
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28; anchors.rightMargin: 28; anchors.bottomMargin: 16
        spacing: Theme.gap

        // ---------- session list ----------
        ColumnLayout {
            Layout.preferredWidth: 340; Layout.maximumWidth: 340; Layout.fillHeight: true
            spacing: 10
            SectionTitle { title: qsTr("Sessions"); subtitle: qsTr("Every scan, image and recovery is kept here.") }
            ListView {
                id: list
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; spacing: 8
                model: backend.sessions
                delegate: Rectangle {
                    width: ListView.view.width
                    height: col.implicitHeight + 24
                    radius: Theme.radius
                    color: backend.viewId === sid ? Theme.accentSoft : ma.containsMouse ? Theme.hover : Theme.surface
                    border.color: backend.viewId === sid ? Theme.accent : Theme.border
                    Accessible.role: Accessible.ListItem
                    Accessible.name: title + ", " + mode + ", " + status
                    ColumnLayout {
                        id: col
                        anchors.fill: parent; anchors.margins: 12
                        spacing: 5
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: title === "" ? qsTr("(untitled)") : title; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true }
                            Chip { text: mode; tone: mode === "forensic" ? "warn" : "neutral"; glyph: mode === "forensic" ? "⚖" : "" }
                        }
                        Text { text: created.replace("T", " ").replace("Z", " UTC"); color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font }
                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            Chip { text: status; tone: status === "completed" ? "good" : (status === "failed" || status === "cancelled") ? "bad" : "neutral" }
                            Chip { visible: caseId !== ""; text: caseId; tone: "neutral" }
                            Chip { visible: locked; text: qsTr("locked"); tone: "neutral"; glyph: "🔒" }
                        }
                    }
                    MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: backend.selectSession(sid) }
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: qsTr("No sessions yet. Open a disk image to start one.")
                    color: Theme.textFaint; font.pixelSize: 13; font.family: Theme.font; width: parent.width - 40; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter
                }
            }
        }

        // ---------- details ----------
        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: Theme.gap
            visible: page.hasInfo

            Card {
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    SectionTitle { title: (page.info.title || "") === "" ? qsTr("Session") : (page.info.title || ""); subtitle: (page.info.id || "") }
                    Item { Layout.fillWidth: true }
                    SecondaryButton { text: qsTr("Delete…"); onClicked: { page.deleteError = ""; deleteConfirm.open() } }
                    PrimaryButton { text: qsTr("Open results →"); enabled: !backend.busy; onClicked: { if (backend.restoreSession((page.info.id || ""))) page.navigate(4) } }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2; columnSpacing: 30; rowSpacing: 6
                    InfoRow { label: qsTr("Mode"); value: (page.info.mode || ""); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Status"); value: (page.info.status || ""); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Examiner"); value: (page.info.operatorName || "") === "" ? "—" : (page.info.operatorName || ""); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Case / evidence"); value: ((page.info.caseId || "") === "" ? "—" : (page.info.caseId || "")) + " / " + ((page.info.evidenceId || "") === "" ? "—" : (page.info.evidenceId || "")); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Source"); value: (page.info.source || "") === "" ? "—" : (page.info.source || ""); mono: true; Layout.fillWidth: true }
                    InfoRow { label: qsTr("Source size"); value: (page.info.sourceSize || ""); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Source SHA-256"); value: (page.info.sourceSha256 || "") === "" ? "—" : (page.info.sourceSha256 || ""); mono: true; Layout.fillWidth: true }
                    InfoRow { label: qsTr("Created"); value: (page.info.created || ""); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Results"); value: qsTr("%1 findings · %2 exports · %3 images · %4 jobs").arg((page.info.findings || 0)).arg((page.info.exports || 0)).arg((page.info.acquisitions || 0)).arg((page.info.jobs || 0)); Layout.fillWidth: true }
                    InfoRow { label: qsTr("Engine"); value: (page.info.engine || ""); Layout.fillWidth: true }
                }
                RowLayout {
                    Layout.fillWidth: true
                    AppSwitch { checked: !!page.info.locked; onToggled: backend.setRetentionLock(checked); Accessible.name: qsTr("Retention lock") }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 0
                        Text { text: qsTr("Retention lock"); color: Theme.text; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: Theme.font }
                        Text { text: qsTr("Locked sessions cannot be deleted. Unlocking is recorded in the audit trail."); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    }
                }
            }

            Card {
                Layout.fillWidth: true; Layout.fillHeight: true
                RowLayout {
                    Layout.fillWidth: true
                    SectionTitle { title: qsTr("Audit trail"); subtitle: qsTr("Append-only. Each event is chained to the one before it, so changes are detectable.") }
                    Item { Layout.fillWidth: true }
                    Chip {
                        text: backend.auditIntact ? qsTr("hash chain intact") : qsTr("BROKEN at event %1").arg(backend.auditBrokenAt)
                        tone: backend.auditIntact ? "good" : "bad"
                        glyph: backend.auditIntact ? "✓" : "✕"
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    TextField {
                        id: noteField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Add a note to the record (notes are appended, never edited)…")
                        color: Theme.text; placeholderTextColor: Theme.textFaint
                        font.family: Theme.font; font.pixelSize: 13
                        Accessible.name: qsTr("Note text")
                        background: Rectangle { radius: Theme.radiusSmall; color: Theme.surfaceAlt; border.color: noteField.activeFocus ? Theme.accent : Theme.border }
                        onAccepted: addBtn.clicked()
                    }
                    SecondaryButton { id: addBtn; text: qsTr("Add note"); enabled: noteField.text.trim() !== ""; onClicked: { if (backend.addNote(noteField.text)) noteField.text = "" } }
                }
                // header
                RowLayout {
                    Layout.fillWidth: true; spacing: 10
                    Text { text: "#"; color: Theme.textFaint; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; Layout.preferredWidth: 28 }
                    Text { text: qsTr("TIME (UTC)"); color: Theme.textFaint; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; Layout.preferredWidth: 150 }
                    Text { text: qsTr("ACTOR"); color: Theme.textFaint; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; Layout.preferredWidth: 110 }
                    Text { text: qsTr("BASIS"); color: Theme.textFaint; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; Layout.preferredWidth: 74 }
                    Text { text: qsTr("EVENT"); color: Theme.textFaint; font.pixelSize: 11; font.weight: Font.Bold; font.family: Theme.font; Layout.fillWidth: true }
                }
                ListView {
                    id: trail
                    Layout.fillWidth: true; Layout.fillHeight: true
                    clip: true
                    model: backend.audit
                    ScrollBar.vertical: ScrollBar { }
                    delegate: Rectangle {
                        width: ListView.view.width
                        height: ecol.implicitHeight + 12
                        color: index % 2 === 0 ? Theme.surfaceAlt : "transparent"
                        radius: 4
                        ColumnLayout {
                            id: ecol
                            anchors.fill: parent; anchors.margins: 6
                            spacing: 2
                            RowLayout {
                                Layout.fillWidth: true; spacing: 10
                                Text { text: seq; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.mono; Layout.preferredWidth: 28 }
                                Text { text: time.replace("T", " ").replace("Z", ""); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.mono; Layout.preferredWidth: 150 }
                                Text { text: actor; color: Theme.text; font.pixelSize: 12; font.family: Theme.font; Layout.preferredWidth: 110; elide: Text.ElideRight }
                                Chip { Layout.preferredWidth: 74; text: origin; tone: page.originTone(origin) }
                                Text { text: action + (result !== "ok" ? "  [" + result + "]" : ""); color: result === "ok" ? Theme.text : Theme.bad; font.pixelSize: 13; font.family: Theme.font; Layout.fillWidth: true; elide: Text.ElideRight }
                            }
                            Text {
                                visible: details !== "" || object !== ""
                                text: (object !== "" ? object + (details !== "" ? "  —  " : "") : "") + details
                                color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                Layout.fillWidth: true; Layout.leftMargin: 38
                                maximumLineCount: 3; elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }

        // empty state
        ColumnLayout {
            visible: !page.hasInfo
            Layout.fillWidth: true; Layout.fillHeight: true
            Item { Layout.fillHeight: true }
            Text { text: "☷"; color: Theme.textFaint; font.pixelSize: 40; Layout.alignment: Qt.AlignHCenter }
            Text { text: qsTr("Select a session"); color: Theme.text; font.pixelSize: 18; font.weight: Font.DemiBold; font.family: Theme.font; Layout.alignment: Qt.AlignHCenter }
            Text { text: qsTr("See what was done, by whom and when, and reopen the results."); color: Theme.textDim; font.pixelSize: 14; font.family: Theme.font; Layout.alignment: Qt.AlignHCenter }
            Item { Layout.fillHeight: true }
        }
    }
}

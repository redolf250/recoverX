import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: page
    property real offset: 0
    property var rows: []
    property var bookmarks: []
    property real total: 0
    readonly property int visibleRows: 28
    readonly property real maxOffset: Math.max(0, backend.hexSize() - 16 * visibleRows)

    function reload() { total = backend.hexSize(); rows = backend.hexRows(offset, visibleRows) }
    function goTo(o) { offset = Math.max(0, Math.min(Math.floor(o / 16) * 16, backend.hexSize() > 0 ? backend.hexSize() - 1 : 0)); reload() }
    Component.onCompleted: reload()
    Connections {
        target: backend
        function onSourceChanged() { page.offset = 0; page.reload() }
        function onHexRegionChanged() { page.offset = 0; page.reload() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 28; anchors.rightMargin: 28; anchors.bottomMargin: 16
        spacing: 12

        // toolbar
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            AppComboBox {
                id: region
                Layout.preferredWidth: 220
                model: { var dep = backend.partitionSummary; return [qsTr("Whole source")].concat(Array.from({ length: backend.partitions.rowCount() }, function (_, i) { return qsTr("Partition %1").arg(i + 1) })) }
                font.family: Theme.font; font.pixelSize: 13
                enabled: backend.hasSource
                Accessible.name: qsTr("Region to view")
                onActivated: backend.setHexRegion(currentIndex - 1)
            }
            Text { text: qsTr("Go to"); color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
            TextField {
                id: gotoField
                Layout.preferredWidth: 140
                placeholderText: "0x0 or decimal"
                color: Theme.text; placeholderTextColor: Theme.textFaint
                font.family: Theme.mono; font.pixelSize: 13
                enabled: backend.hasSource
                Accessible.name: qsTr("Go to offset")
                background: Rectangle { radius: Theme.radiusSmall; color: Theme.surface; border.color: gotoField.activeFocus ? Theme.accent : Theme.border }
                onAccepted: { var v = text.indexOf("0x") === 0 ? parseInt(text, 16) : parseInt(text, 10); if (!isNaN(v)) page.goTo(v) }
            }
            Item { width: 14 }
            TextField {
                id: findField
                Layout.fillWidth: true
                placeholderText: asciiBox.checked ? qsTr("Search text…") : qsTr("Search hex bytes, e.g. 25 50 44 46")
                color: Theme.text; placeholderTextColor: Theme.textFaint
                font.family: Theme.mono; font.pixelSize: 13
                enabled: backend.hasSource
                Accessible.name: qsTr("Search pattern")
                background: Rectangle { radius: Theme.radiusSmall; color: Theme.surface; border.color: findField.activeFocus ? Theme.accent : Theme.border }
                onAccepted: findBtn.clicked()
            }
            AppCheckBox {
                id: asciiBox
                text: qsTr("Text")
                font.family: Theme.font; font.pixelSize: 13
            }
            SecondaryButton {
                id: findBtn
                text: qsTr("Find next")
                enabled: backend.hasSource
                onClicked: {
                    var r = backend.searchBytes(findField.text, asciiBox.checked, page.offset + 1)
                    if (r >= 0) page.goTo(r)
                }
            }
            SecondaryButton { text: qsTr("Bookmark"); enabled: backend.hasSource; onClicked: { var b = page.bookmarks.slice(); b.push(page.offset); page.bookmarks = b } }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            spacing: Theme.gap

            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 720; Layout.minimumWidth: 600
                radius: Theme.radius; color: Theme.surface; border.color: Theme.border
                clip: true

                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 14
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16
                        Text { text: qsTr("Offset"); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.mono; Layout.preferredWidth: 96 }
                        Text { text: "00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f"; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.mono; Layout.preferredWidth: 420 }
                        Text { text: "ASCII"; color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.mono }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border; Layout.topMargin: 4; Layout.bottomMargin: 4 }
                    Repeater {
                        model: page.rows
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16
                            Text { text: modelData.offset; color: Theme.accent; font.pixelSize: 13; font.family: Theme.mono; Layout.preferredWidth: 96 }
                            Text { text: modelData.hex; color: modelData.ok ? Theme.text : Theme.bad; font.pixelSize: 13; font.family: Theme.mono; Layout.preferredWidth: 420 }
                            Text { text: modelData.ascii; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.mono; textFormat: Text.PlainText }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    Text {
                        visible: !backend.hasSource
                        text: qsTr("Open a source to inspect its bytes. Unreadable bytes are shown as ?? and are never displayed as zeros.")
                        color: Theme.textFaint; font.pixelSize: 13; font.family: Theme.font; Layout.alignment: Qt.AlignHCenter
                    }
                }
                WheelHandler {
                    onWheel: (e) => { page.goTo(page.offset - Math.sign(e.angleDelta.y) * 16 * 3) }
                }
            }

            ColumnLayout {
                Layout.preferredWidth: 240; Layout.maximumWidth: 240; Layout.minimumWidth: 240; Layout.fillWidth: false; Layout.fillHeight: true
                Layout.alignment: Qt.AlignTop
                spacing: 10
                Card {
                    Layout.fillWidth: true
                    Text { text: qsTr("Viewing"); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font }
                    Text { text: backend.hexRegionName; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    Text { text: qsTr("Position: 0x%1").arg(Math.floor(page.offset).toString(16)); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.mono }
                    Text { text: qsTr("Size: %1").arg(backend.humanBytes(page.total)); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font }
                    RowLayout {
                        Layout.fillWidth: true
                        SecondaryButton { text: "◀"; Layout.fillWidth: true; Accessible.name: qsTr("Previous page"); onClicked: page.goTo(page.offset - 16 * page.visibleRows) }
                        SecondaryButton { text: "▶"; Layout.fillWidth: true; Accessible.name: qsTr("Next page"); onClicked: page.goTo(page.offset + 16 * page.visibleRows) }
                    }
                }
                Card {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Text { text: qsTr("Bookmarks"); color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold; font.family: Theme.font }
                    Text { visible: page.bookmarks.length === 0; text: qsTr("None yet"); color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.font }
                    Repeater {
                        model: page.bookmarks
                        SecondaryButton { text: "0x" + Math.floor(modelData).toString(16); Layout.fillWidth: true; onClicked: page.goTo(modelData) }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }
    }
}

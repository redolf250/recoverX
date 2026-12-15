import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: page
    signal navigate(int index)
    signal openImage()
    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Item { Layout.preferredHeight: 4 }

        // headline stats
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Text { text: qsTr("Current source"); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; font.weight: Font.DemiBold }
                Text {
                    text: backend.hasSource ? backend.sourceName : qsTr("None")
                    color: Theme.text; font.pixelSize: 22; font.weight: Font.DemiBold; font.family: Theme.font
                    elide: Text.ElideRight; Layout.fillWidth: true
                }
                Text {
                    text: backend.hasSource ? backend.sourceKind + " · " + backend.sourceSizeText : qsTr("Open a disk image or pick a device")
                    color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font
                }
            }
            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Text { text: qsTr("Last scan"); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; font.weight: Font.DemiBold }
                Text {
                    text: backend.scanDone ? qsTr("%1 items").arg(backend.totalCount) : qsTr("Not run yet")
                    color: Theme.text; font.pixelSize: 22; font.weight: Font.DemiBold; font.family: Theme.font
                }
                Text {
                    text: backend.scanDone ? qsTr("%1 deleted · %2 carved · %3 not complete").arg(backend.summary.deleted).arg(backend.summary.carved).arg(backend.summary.partial + backend.summary.uncertain)
                                           : qsTr("Scanning only reads; nothing is written")
                    color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font
                }
            }
            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Text { text: qsTr("Detected devices"); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.font; font.weight: Font.DemiBold }
                Text { text: deviceList.count; color: Theme.text; font.pixelSize: 22; font.weight: Font.DemiBold; font.family: Theme.font }
                Text { text: qsTr("physical drives and volumes"); color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            spacing: Theme.gap

            // get started
            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 3
                Layout.alignment: Qt.AlignTop
                SectionTitle { title: qsTr("Get started"); subtitle: qsTr("Pick the safest route for the situation you are in.") }

                Repeater {
                    model: [
                        { t: qsTr("Recover deleted files"), d: qsTr("Guided scan: find deleted files, preview them, and save the ones you want to a different drive."), a: 2, primary: true },
                        { t: qsTr("Create an image of a drive first"), d: qsTr("Best for failing or valuable drives. Copies sector by sector with retry limits, so later work never touches the original."), a: 3, primary: false },
                        { t: qsTr("Choose a device or image"), d: qsTr("See attached drives, partitions and what is on them."), a: 1, primary: false }
                    ]
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: row.implicitHeight + 28
                        radius: Theme.radiusSmall
                        color: ma.containsMouse ? Theme.hover : Theme.surfaceAlt
                        border.color: modelData.primary ? Theme.accent : Theme.border
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.t
                        RowLayout {
                            id: row
                            anchors.fill: parent; anchors.margins: 14
                            spacing: 14
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 3
                                Text { text: modelData.t; color: Theme.text; font.pixelSize: 15; font.weight: Font.DemiBold; font.family: Theme.font }
                                Text { text: modelData.d; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                            Text { text: "→"; color: Theme.accent; font.pixelSize: 20; font.family: Theme.font }
                        }
                        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.navigate(modelData.a) }
                    }
                }
            }

            // safety notes
            Card {
                Layout.fillWidth: true; Layout.preferredWidth: 2
                Layout.alignment: Qt.AlignTop
                SectionTitle { title: qsTr("Before you scan"); subtitle: qsTr("What gives the best chance of getting files back.") }
                Repeater {
                    model: [
                        qsTr("Stop using the drive. New writes can overwrite deleted files for good."),
                        qsTr("Save recovered files to a different drive than the one you are scanning."),
                        qsTr("SSDs often erase deleted data (TRIM). Recovery there may not be possible."),
                        qsTr("If a drive clicks, disconnects or is very slow, image it with limited retries, or ask a data recovery lab."),
                        qsTr("RecoverX does not bypass encryption or passwords.")
                    ]
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "•"; color: Theme.accent; font.pixelSize: 16; Layout.alignment: Qt.AlignTop }
                        Text { text: modelData; color: Theme.text; font.pixelSize: 13; font.family: Theme.font; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    }
                }
            }
        }

        // devices
        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28; Layout.rightMargin: 28
            Layout.bottomMargin: 24
            RowLayout {
                Layout.fillWidth: true
                SectionTitle { title: qsTr("Connected storage") }
                Item { Layout.fillWidth: true }
                SecondaryButton { text: qsTr("Refresh"); onClicked: backend.refreshDevices() }
                SecondaryButton { text: qsTr("All devices"); onClicked: page.navigate(1) }
            }
            ListView {
                id: deviceList
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(count, 5) * 46
                interactive: false
                model: backend.devices
                delegate: RowLayout {
                    width: ListView.view.width
                    height: 46
                    spacing: 12
                    Text { text: kind === "volume" ? "▭" : "▮"; color: Theme.accent; font.pixelSize: 18; font.family: Theme.font }
                    ColumnLayout {
                        spacing: 0; Layout.fillWidth: true
                        Text { text: name; color: Theme.text; font.pixelSize: 14; font.family: Theme.font; elide: Text.ElideRight; Layout.fillWidth: true }
                        Text { text: devId; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.mono }
                    }
                    Chip { text: kind; tone: "neutral" }
                    Chip { visible: isSystem; text: qsTr("system"); tone: "bad"; glyph: "!" }
                    Chip { visible: mounted && !isSystem; text: qsTr("mounted"); tone: "warn"; glyph: "!" }
                    Text { text: capacity; color: Theme.textDim; font.pixelSize: 13; font.family: Theme.font; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                }
            }
        }
    }
}

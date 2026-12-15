import QtQuick
import RecoverX
import QtQuick.Layouts

// Plain-language notice: says what the risk is and what to do (NFR-USE-002).
Rectangle {
    id: box
    property string tone: "warn"      // warn | bad | accent | good
    property string title: ""
    property var lines: []
    visible: lines.length > 0 || title !== ""
    implicitHeight: col.implicitHeight + 24
    radius: Theme.radiusSmall
    color: Theme.toneSoft(tone)
    border.color: Qt.rgba(Theme.toneColor(tone).r, Theme.toneColor(tone).g, Theme.toneColor(tone).b, 0.5)
    border.width: 1
    Layout.fillWidth: true

    ColumnLayout {
        id: col
        anchors.fill: parent
        anchors.margins: 12
        spacing: 4
        Text {
            visible: box.title !== ""
            text: (box.tone === "bad" ? "✕  " : box.tone === "good" ? "✓  " : box.tone === "accent" ? "ⓘ  " : "⚠  ") + box.title
            color: Theme.toneColor(box.tone)
            font.family: Theme.font
            font.pixelSize: 13
            font.weight: Font.DemiBold
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: box.lines
            Text {
                text: modelData
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: 13
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
    }
}

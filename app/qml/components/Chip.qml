import QtQuick
import RecoverX
import QtQuick.Layouts

// Status chip. Always carries text (and optionally a glyph) so colour is never the only signal.
Rectangle {
    id: chip
    property string text: ""
    property string tone: "neutral"   // neutral | accent | good | warn | bad
    property string glyph: ""
    implicitHeight: 22
    implicitWidth: row.implicitWidth + 16
    radius: 11
    color: Theme.toneSoft(tone)
    border.width: 1
    border.color: Qt.rgba(Theme.toneColor(tone).r, Theme.toneColor(tone).g, Theme.toneColor(tone).b, 0.45)
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 4
        Text {
            visible: chip.glyph !== ""
            text: chip.glyph
            color: Theme.toneColor(chip.tone)
            font.pixelSize: 11
            font.family: Theme.font
            font.weight: Font.Bold
        }
        Text {
            text: chip.text
            color: Theme.toneColor(chip.tone)
            font.pixelSize: 12
            font.family: Theme.font
            font.weight: Font.Medium
        }
    }
}

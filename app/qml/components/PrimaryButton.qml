import QtQuick
import RecoverX
import QtQuick.Controls.Basic

Button {
    id: b
    implicitHeight: 38
    leftPadding: 18
    rightPadding: 18
    font.family: Theme.font
    font.pixelSize: 14
    font.weight: Font.DemiBold
    Accessible.name: text
    focusPolicy: Qt.StrongFocus

    contentItem: Text {
        text: b.text
        font: b.font
        color: b.enabled ? Theme.accentText : Theme.textFaint
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: !b.enabled ? Theme.surfaceAlt : b.down ? Qt.darker(Theme.accentButton, 1.2) : b.hovered ? Qt.lighter(Theme.accentButton, 1.15) : Theme.accentButton
        border.width: b.activeFocus ? 2 : 0
        border.color: Theme.text
    }
}

import QtQuick
import RecoverX
import QtQuick.Controls.Basic

Button {
    id: b
    implicitHeight: 38
    leftPadding: 16
    rightPadding: 16
    font.family: Theme.font
    font.pixelSize: 14
    Accessible.name: text
    focusPolicy: Qt.StrongFocus

    contentItem: Text {
        text: b.text
        font: b.font
        color: b.enabled ? Theme.text : Theme.textFaint
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: b.down ? Theme.hover : b.hovered ? Theme.hover : "transparent"
        border.width: b.activeFocus ? 2 : 1
        border.color: b.activeFocus ? Theme.accent : Theme.border
    }
}

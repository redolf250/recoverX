import QtQuick
import RecoverX
import QtQuick.Controls.Basic

Switch {
    id: s
    implicitHeight: 28
    implicitWidth: 48
    padding: 0
    focusPolicy: Qt.StrongFocus
    indicator: Rectangle {
        implicitWidth: 44
        implicitHeight: 24
        x: s.leftPadding
        y: (s.height - height) / 2
        radius: 12
        color: s.checked ? Theme.accentButton : Theme.surfaceAlt
        border.width: s.activeFocus ? 2 : 1
        border.color: s.activeFocus ? Theme.accent : (s.checked ? Theme.accentButton : Theme.textFaint)
        Rectangle {
            x: s.checked ? parent.width - width - 3 : 3
            anchors.verticalCenter: parent.verticalCenter
            width: 18; height: 18; radius: 9
            color: s.checked ? "#ffffff" : Theme.textDim
            Behavior on x { NumberAnimation { duration: 110 } }
        }
    }
    contentItem: Item { }
}

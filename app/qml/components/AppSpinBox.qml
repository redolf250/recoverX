import QtQuick
import RecoverX
import QtQuick.Controls.Basic

SpinBox {
    id: s
    editable: true
    implicitHeight: 36
    implicitWidth: 150
    font.family: Theme.font
    font.pixelSize: 13
    focusPolicy: Qt.StrongFocus

    contentItem: TextInput {
        text: s.textFromValue(s.value, s.locale)
        color: Theme.text
        font: s.font
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        readOnly: !s.editable
        validator: s.validator
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        selectByMouse: true
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: Theme.surface
        border.width: 1
        border.color: s.activeFocus ? Theme.accent : Theme.border
    }
    up.indicator: Rectangle {
        x: s.mirrored ? 0 : s.width - width
        height: s.height; implicitWidth: 34
        color: s.up.pressed ? Theme.hover : "transparent"
        radius: Theme.radiusSmall
        Text { anchors.centerIn: parent; text: "+"; color: s.up.indicator.enabled ? Theme.text : Theme.textFaint; font.pixelSize: 16 }
    }
    down.indicator: Rectangle {
        x: s.mirrored ? s.width - width : 0
        height: s.height; implicitWidth: 34
        color: s.down.pressed ? Theme.hover : "transparent"
        radius: Theme.radiusSmall
        Text { anchors.centerIn: parent; text: "−"; color: Theme.text; font.pixelSize: 16 }
    }
}

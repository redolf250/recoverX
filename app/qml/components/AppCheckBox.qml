import QtQuick
import RecoverX
import QtQuick.Controls.Basic

CheckBox {
    id: c
    font.family: Theme.font
    font.pixelSize: 13
    spacing: 8
    padding: 0
    focusPolicy: Qt.StrongFocus

    indicator: Rectangle {
        implicitWidth: 20
        implicitHeight: 20
        x: c.leftPadding
        y: c.topPadding + (c.availableHeight - height) / 2
        radius: 5
        color: c.checked ? Theme.accentButton : "transparent"
        border.width: c.activeFocus ? 2 : 1
        border.color: c.checked ? Theme.accentButton : (c.activeFocus ? Theme.accent : Theme.textFaint)
        Text {
            anchors.centerIn: parent
            text: "✓"
            visible: c.checked
            color: "#ffffff"
            font.pixelSize: 13
            font.weight: Font.Bold
        }
    }
    contentItem: Text {
        text: c.text
        color: Theme.text
        font: c.font
        wrapMode: Text.WordWrap
        leftPadding: c.indicator.width + (c.text !== "" ? c.spacing : 0)
        verticalAlignment: Text.AlignVCenter
    }
}

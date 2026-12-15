import QtQuick
import RecoverX
import QtQuick.Layouts

RowLayout {
    property string label: ""
    property string value: ""
    property bool mono: false
    spacing: 12
    Layout.fillWidth: true
    Text {
        text: parent.label
        color: Theme.textDim
        font.family: Theme.font
        font.pixelSize: 13
        Layout.preferredWidth: 120
        Layout.alignment: Qt.AlignTop
    }
    Text {
        text: parent.value
        color: Theme.text
        font.family: parent.mono ? Theme.mono : Theme.font
        font.pixelSize: 13
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        Layout.fillWidth: true
        textFormat: Text.PlainText
    }
}

import QtQuick
import RecoverX
import QtQuick.Layouts

ColumnLayout {
    property string title: ""
    property string subtitle: ""
    spacing: 2
    Text {
        text: parent.title
        color: Theme.text
        font.family: Theme.font
        font.pixelSize: 16
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Text {
        visible: parent.subtitle !== ""
        text: parent.subtitle
        color: Theme.textDim
        font.family: Theme.font
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}

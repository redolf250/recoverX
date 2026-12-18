import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

Button {
    id: nav
    property bool current: false
    property string glyph: ""
    property bool collapsed: false
    implicitHeight: 40
    implicitWidth: collapsed ? 40 : -1
    Layout.fillWidth: !collapsed
    Layout.alignment: collapsed ? Qt.AlignHCenter : 0
    font.family: Theme.font
    font.pixelSize: 14
    Accessible.name: text
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    ToolTip.visible: collapsed && hovered
    ToolTip.delay: 400
    ToolTip.text: text

    contentItem: RowLayout {
        spacing: 12
        Text {
            text: nav.glyph
            color: nav.current ? Theme.accent : Theme.textDim
            font.pixelSize: 16
            font.family: Theme.font
            Layout.preferredWidth: 20
            Layout.alignment: Qt.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }
        Text {
            visible: !nav.collapsed
            text: nav.text
            color: nav.current ? Theme.text : Theme.textDim
            font.family: nav.font.family
            font.pixelSize: nav.font.pixelSize
            font.weight: nav.current ? Font.DemiBold : Font.Normal
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: nav.current ? Theme.accentSoft : nav.hovered ? Theme.hover : "transparent"
        border.width: nav.activeFocus ? 2 : 0
        border.color: Theme.accent
        Rectangle {
            visible: nav.current
            width: 3
            height: parent.height - 14
            radius: 2
            color: Theme.accent
            anchors.verticalCenter: parent.verticalCenter
            x: 0
        }
    }
}

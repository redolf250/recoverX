import QtQuick
import RecoverX
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Phase + progress; indeterminate phases never show a misleading percentage (SRS 11.3).
Card {
    id: panel
    property string phase: ""
    property real value: 0
    property bool indeterminate: false
    property string detail: ""
    property bool cancellable: true
    signal cancelRequested()

    RowLayout {
        Layout.fillWidth: true
        Text {
            text: panel.phase
            color: Theme.text
            font.family: Theme.font
            font.pixelSize: 15
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        Text {
            visible: !panel.indeterminate
            text: Math.round(panel.value * 100) + "%"
            color: Theme.textDim
            font.family: Theme.font
            font.pixelSize: 14
        }
        SecondaryButton {
            visible: panel.cancellable
            text: qsTr("Cancel")
            onClicked: panel.cancelRequested()
        }
    }
    ProgressBar {
        id: bar
        Layout.fillWidth: true
        from: 0
        to: 1
        value: panel.value
        indeterminate: panel.indeterminate
        Accessible.name: panel.phase
        background: Rectangle { implicitHeight: 8; radius: 4; color: Theme.surfaceAlt }
        contentItem: Item {
            Rectangle {
                visible: !bar.indeterminate
                width: bar.visualPosition * parent.width
                height: parent.height
                radius: 4
                color: Theme.accent
            }
            Rectangle {
                visible: bar.indeterminate
                width: parent.width * 0.3
                height: parent.height
                radius: 4
                color: Theme.accent
                SequentialAnimation on x {
                    running: bar.indeterminate && panel.visible
                    loops: Animation.Infinite
                    NumberAnimation { from: 0; to: bar.width * 0.7; duration: 900; easing.type: Easing.InOutQuad }
                    NumberAnimation { from: bar.width * 0.7; to: 0; duration: 900; easing.type: Easing.InOutQuad }
                }
            }
        }
    }
    Text {
        visible: panel.detail !== ""
        text: panel.detail
        color: Theme.textDim
        font.family: Theme.font
        font.pixelSize: 13
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }
}

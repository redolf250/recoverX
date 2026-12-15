import QtQuick
import RecoverX
import QtQuick.Layouts

Rectangle {
    id: card
    default property alias content: inner.data
    property int padding: 18
    property bool raised: false
    color: raised ? Theme.surfaceAlt : Theme.surface
    border.color: Theme.border
    border.width: 1
    radius: Theme.radius
    implicitHeight: inner.implicitHeight + padding * 2
    implicitWidth: inner.implicitWidth + padding * 2

    ColumnLayout {
        id: inner
        anchors.fill: parent
        anchors.margins: card.padding
        spacing: 10
    }
}

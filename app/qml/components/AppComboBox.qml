import QtQuick
import RecoverX
import QtQuick.Controls.Basic

ComboBox {
    id: c
    font.family: Theme.font
    font.pixelSize: 13
    implicitHeight: 36
    focusPolicy: Qt.StrongFocus

    background: Rectangle {
        radius: Theme.radiusSmall
        color: Theme.surface
        border.width: 1
        border.color: c.activeFocus || c.popup.visible ? Theme.accent : Theme.border
    }
    contentItem: Text {
        leftPadding: 12
        rightPadding: 30
        text: c.displayText
        color: Theme.text
        font: c.font
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Text {
        x: c.width - width - 12
        y: (c.height - height) / 2
        text: "▾"
        color: Theme.textDim
        font.pixelSize: 12
    }
    delegate: ItemDelegate {
        width: c.width
        height: 34
        highlighted: c.highlightedIndex === index
        contentItem: Text {
            text: c.textRole ? (Array.isArray(c.model) ? modelData[c.textRole] : model[c.textRole]) : modelData
            color: Theme.text
            font: c.font
            verticalAlignment: Text.AlignVCenter
            leftPadding: 4
            elide: Text.ElideRight
        }
        background: Rectangle { color: parent.highlighted ? Theme.hover : "transparent"; radius: 4 }
    }
    popup: Popup {
        y: c.height + 2
        width: c.width
        padding: 4
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 320)
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: c.popup.visible ? c.delegateModel : null
            currentIndex: c.highlightedIndex
        }
        background: Rectangle { color: Theme.surface; border.color: Theme.border; radius: Theme.radiusSmall }
    }
}

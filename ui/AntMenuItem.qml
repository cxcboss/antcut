import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: option
    property string shortcutText: ""
    implicitHeight: 30
    leftPadding: 22
    rightPadding: 12
    hoverEnabled: true
    opacity: enabled ? 1 : .48
    contentItem: Item {
        implicitWidth: title.implicitWidth + (shortcut.visible ? 14 + shortcut.implicitWidth : 0)
        implicitHeight: title.implicitHeight
        LabelText { id: title; text: option.text; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
        LabelText {
            id: shortcut
            visible: !!option.shortcutText
            text: option.shortcutText
            font.pixelSize: 11
            color: Theme.secondary
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    indicator: LabelText {
        visible: option.checkable && option.checked
        x: 6
        y: (option.height - height) / 2
        text: "✓"
        font.pixelSize: 12
    }
    background: Rectangle {
        radius: Theme.controlRadius - 1
        color: option.down ? Theme.pressed : option.highlighted || option.hovered ? Theme.hover : "transparent"
        border.color: option.visualFocus ? Theme.focus : "transparent"
    }
}

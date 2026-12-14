import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: option
    property string shortcutText: ""
    implicitHeight: Theme.controlSm
    leftPadding: 22
    rightPadding: 12
    hoverEnabled: enabled
    opacity: enabled ? 1 : .48
    contentItem: Item {
        id: body
        implicitWidth: title.implicitWidth + (shortcut.visible ? 12 + shortcut.implicitWidth : 0)
        implicitHeight: title.implicitHeight
        LabelText {
            id: title
            objectName: "menuItemTitle"
            text: option.text
            textFormat: Text.PlainText
            font.pixelSize: 12
            width: Math.max(0, body.width - (shortcut.visible ? shortcut.width + 12 : 0))
            anchors.verticalCenter: parent.verticalCenter
        }
        LabelText {
            id: shortcut
            objectName: "menuItemShortcut"
            visible: !!option.shortcutText
            width: Math.min(implicitWidth, body.width * .45)
            text: option.shortcutText
            font.pixelSize: 11
            color: Theme.secondary
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    ToolTip.visible: option.enabled && option.hovered && title.truncated && !option.down
    ToolTip.text: option.text
    ToolTip.delay: 500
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

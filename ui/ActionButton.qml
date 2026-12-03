import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: root
    property string glyph: ""
    property bool primary: false
    property color primaryColor: Theme.primary
    property color primaryTextColor: primaryColor == Theme.accent ? Theme.accentText : Theme.inverseText
    property bool active: false
    property bool plain: false
    property string hint: ""
    implicitHeight: 32
    implicitWidth: Math.max(30, 18 + (glyph ? 15 : 0) + (glyph && text ? 6 : 0) + buttonLabel.implicitWidth)
    hoverEnabled: true
    opacity: enabled ? 1 : 0.42
    Accessible.name: text || hint
    ToolTip.visible: hovered && hint.length
    ToolTip.text: hint
    ToolTip.delay: 450
    background: Rectangle {
        color: root.primary ? Theme.buttonFill(root.primaryColor, root.down, root.hovered) : root.down ? Theme.pressed : root.active ? Theme.selected : root.hovered ? Theme.hover : root.plain ? "transparent" : Theme.control
        radius: Theme.controlRadius
        border.color: root.visualFocus ? Theme.focus : "transparent"
    }
    contentItem: Item {
        Row {
            id: body
            anchors.centerIn: parent
            spacing: 6
            ThemedIcon {
                visible: root.glyph.length > 0 && root.glyph !== "grid"
                source: visible ? "icons/" + root.glyph + ".svg" : ""
                width: 15
                height: 15
                color: root.primary ? root.primaryTextColor : Theme.secondary
                anchors.verticalCenter: parent.verticalCenter
                fillMode: Image.PreserveAspectFit
            }
            LabelText {
                id: buttonLabel
                width: Math.max(0, Math.min(implicitWidth, root.availableWidth - 16 - (root.glyph ? 21 : 0)))
                visible: root.text.length > 0
                text: root.text
                color: root.primary ? root.primaryTextColor : Theme.text
                font.pixelSize: 12
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: root
    property string glyph: ""
    property int glyphSize: 15
    property bool primary: false
    property color primaryColor: Theme.primary
    property color primaryTextColor: primaryColor == Theme.accent ? Theme.accentText : Theme.inverseText
    property bool active: false
    property bool plain: false
    // Opt-in for controls over a dark video overlay. Default appearance is unchanged.
    property bool darkOverlay: false
    property string hint: ""
    implicitHeight: Theme.controlSm
    implicitWidth: Math.max(Theme.controlSm, 18 + (glyph ? glyphSize : 0) + (glyph && text ? 6 : 0) + buttonLabel.implicitWidth)
    hoverEnabled: enabled
    opacity: enabled ? 1 : 0.42
    Accessible.name: text || hint
    // Scale visual children only. Keep the hit rectangle and layout fixed.
    property real pressScale: down && enabled && !Theme.reduceMotion ? 0.97 : 1
    Behavior on pressScale { enabled: !Theme.reduceMotion; NumberAnimation { duration: 95; easing.type: Easing.OutCubic } }
    ToolTip.visible: enabled && hovered && hint.length
    ToolTip.text: hint
    ToolTip.delay: 450
    background: Rectangle {
        scale: root.pressScale
        color: root.darkOverlay ? (root.down ? Theme.previewControlPressed : root.active ? Theme.previewControlSelected
                : root.hovered ? Theme.previewControlHover : root.plain ? "transparent" : Theme.previewControlRest)
            : root.primary ? Theme.buttonFill(root.primaryColor, root.down, root.hovered) : root.down ? Theme.pressed : root.active ? Theme.selected : root.hovered ? Theme.hover : root.plain ? "transparent" : Theme.control
        radius: Theme.controlRadius
        border.color: root.visualFocus ? (root.darkOverlay ? Theme.previewControlFocus : Theme.focus) : "transparent"
    }
    contentItem: Item {
        scale: root.pressScale
        Row {
            id: body
            anchors.centerIn: parent
            spacing: 6
            ThemedIcon {
                visible: root.glyph.length > 0 && root.glyph !== "grid"
                source: visible ? "icons/" + root.glyph + ".svg" : ""
                width: root.glyphSize
                height: root.glyphSize
                color: root.darkOverlay ? Theme.previewControlInk : root.primary ? root.primaryTextColor : Theme.secondary
                anchors.verticalCenter: parent.verticalCenter
                fillMode: Image.PreserveAspectFit
            }
            LabelText {
                id: buttonLabel
                width: Math.max(0, Math.min(implicitWidth, root.availableWidth - 16 - (root.glyph ? root.glyphSize + 6 : 0)))
                visible: root.text.length > 0
                text: root.text
                color: root.darkOverlay ? Theme.previewControlInk : root.primary ? root.primaryTextColor : Theme.text
                font.pixelSize: 12
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}

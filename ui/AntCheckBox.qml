import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: control
    hoverEnabled: enabled
    spacing: 8
    leftPadding: 0
    topPadding: 4
    bottomPadding: 4
    implicitHeight: Theme.controlSm
    indicator: Rectangle {
        width: 16
        height: 16
        x: control.leftPadding
        y: (control.height - height) / 2
        radius: 4
        color: control.checked ? Theme.buttonFill(Theme.primary, control.down, control.hovered) : control.down ? Theme.pressed : control.hovered ? Theme.hover : Theme.inset
        border.color: control.visualFocus ? Theme.focus : control.checked ? Theme.primary : Theme.strongLine
        LabelText {
            anchors.centerIn: parent
            visible: control.checked
            text: "✓"
            color: Theme.inverseText
            font.pixelSize: 12
            font.weight: Font.Bold
        }
    }
    contentItem: LabelText {
        text: control.text
        leftPadding: control.indicator.width + control.spacing
        color: control.enabled ? Theme.text : Theme.disabled
    }
}

import QtQuick
import QtQuick.Controls.Basic

Slider {
    id: slider
    property bool darkOverlay: false
    property bool indeterminate: false
    implicitHeight: Theme.controlSm
    implicitWidth: 90
    leftPadding: 5
    rightPadding: 5
    hoverEnabled: enabled
    opacity: enabled ? 1 : .46
    background: Rectangle {
        x: slider.leftPadding
        y: (slider.height - height) / 2
        width: slider.availableWidth
        height: 3
        radius: 2
        color: slider.darkOverlay ? "#83878c" : Theme.line
        Rectangle {
            visible: !slider.indeterminate || slider.pressed
            width: slider.visualPosition * parent.width
            height: parent.height
            radius: parent.radius
            color: slider.darkOverlay ? "#ffffff" : slider.pressed ? Theme.primary : Theme.secondary
        }
    }
    handle: Rectangle {
        visible: !slider.indeterminate || slider.pressed
        x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
        y: (slider.height - height) / 2
        width: 10
        height: 14
        radius: 4
        color: slider.darkOverlay ? "#ffffff" : slider.pressed ? Theme.primary : slider.hovered ? Theme.hover : Theme.surface
        border.color: slider.visualFocus ? Theme.focus : Theme.strongLine
    }
}

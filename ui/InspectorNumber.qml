import QtQuick
import QtQuick.Controls.Basic

SpinBox {
    id: field
    required property real amount
    required property real minimum
    required property real maximum
    property int decimals: 0
    property real increment: 1
    property string suffix: ""
    required property string label
    signal edited(real number)
    readonly property int precision: Math.pow(10, decimals)
    implicitWidth: 66
    implicitHeight: 26
    editable: true
    hoverEnabled: true
    wheelEnabled: false
    Accessible.name: label
    from: Math.round(minimum * precision)
    to: Math.max(from, Math.round(maximum * precision))
    stepSize: Math.max(1, Math.round(increment * precision))
    value: Math.round(amount * precision)
    leftPadding: 3
    rightPadding: 15
    validator: DoubleValidator {
        bottom: field.minimum
        top: field.maximum
        decimals: field.decimals
        notation: DoubleValidator.StandardNotation
        locale: "C"
    }
    textFromValue: (v, locale) => (v / precision).toFixed(decimals)
    valueFromText: (s, locale) => Math.round(Number(s.trim()) * precision)
    onValueModified: edited(value / precision)
    background: Rectangle {
        radius: 5
        color: Theme.control
        border.color: field.activeFocus || field.visualFocus ? Theme.focus : Theme.line
    }
    contentItem: TextInput {
        id: input
        text: field.displayText
        color: Theme.text
        font.pixelSize: 11
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        readOnly: !field.editable
        selectByMouse: true
        validator: field.validator
        clip: true
        rightPadding: suffixLabel.visible ? suffixLabel.implicitWidth + 2 : 0
        LabelText {
            id: suffixLabel
            visible: !input.activeFocus && !!field.suffix
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: field.suffix
            font.pixelSize: 10
            color: Theme.secondary
        }
    }
    component Arrow: Item {
        required property bool upward
        implicitWidth: 14
        implicitHeight: 12
        width: 14
        height: field.height / 2
        x: field.width - width
        y: upward ? 0 : height
        Rectangle {
            anchors.fill: parent
            radius: 3
            color: (parent.upward ? field.up.pressed : field.down.pressed) ? Theme.pressed
                   : (parent.upward ? field.up.hovered : field.down.hovered) ? Theme.hover : "transparent"
        }
        ThemedIcon {
            color: Theme.secondary
            anchors.centerIn: parent
            width: 11
            height: 11
            source: "icons/homeRight.svg"
            rotation: parent.upward ? -90 : 90
        }
    }
    up.indicator: Arrow { upward: true }
    down.indicator: Arrow { upward: false }
}

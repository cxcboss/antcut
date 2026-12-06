import QtQuick
import QtQuick.Controls.Basic

SpinBox {
    id: field
    required property real amount
    required property real minimum
    required property real maximum
    property bool mixed: false
    property int decimals: 0
    property real increment: 1
    property string suffix: ""
    required property string label
    signal edited(real number)
    readonly property int precision: Math.pow(10, decimals)
    readonly property real arrowWidth: Math.max(22, height)
    implicitWidth: 105
    implicitHeight: 26
    editable: true
    hoverEnabled: true
    wheelEnabled: false
    Accessible.name: label
    from: Math.round(minimum * precision)
    to: Math.max(from, Math.round(maximum * precision))
    stepSize: Math.max(1, Math.round(increment * precision))
    value: Math.round(amount * precision)
    leftPadding: 5
    rightPadding: arrowWidth * 2 + 4
    validator: DoubleValidator {
        bottom: field.minimum
        top: field.maximum
        decimals: field.decimals
        notation: DoubleValidator.StandardNotation
        locale: "C"
    }
    textFromValue: (v, locale) => (v / precision).toFixed(decimals)
    valueFromText: (s, locale) => Math.round(Number(s.trim()) * precision)
    onValueModified: if (!input.mixedDraft) edited(value / precision)
    background: Rectangle {
        radius: 5
        color: Theme.control
        border.color: field.activeFocus || field.visualFocus ? Theme.focus : Theme.line
    }
    contentItem: TextInput {
        id: input
        property bool mixedDraft: false
        text: field.displayText
        onTextEdited: mixedDraft = field.mixed
        onEditingFinished: {
            if (!mixedDraft) return
            mixedDraft = false
            if (field.mixed && acceptableInput) field.edited(Number(text))
        }
        color: field.mixed && !activeFocus ? "transparent" : Theme.text
        font.pixelSize: 11
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        readOnly: !field.editable
        selectByMouse: true
        validator: field.validator
        clip: true
        rightPadding: suffixLabel.visible ? suffixLabel.implicitWidth + 2 : 0
        TextActions { target: input }
        LabelText {
            anchors.centerIn: parent
            visible: field.mixed && !input.activeFocus
            text: "多值"
            font.pixelSize: 11
            color: Theme.secondary
        }
        LabelText {
            id: suffixLabel
            visible: !field.mixed && !input.activeFocus && !!field.suffix
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: field.suffix
            font.pixelSize: 10
            color: Theme.secondary
        }
    }
    component Arrow: Item {
        required property bool upward
        width: field.arrowWidth
        height: field.height
        x: field.width - width * (upward ? 1 : 2)
        y: 0
        Rectangle {
            height: parent.height - 4
            width: 1
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.line
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: 3
            color: (parent.upward ? field.up.pressed : field.down.pressed) ? Theme.pressed
                   : (parent.upward ? field.up.hovered : field.down.hovered) ? Theme.hover : "transparent"
        }
        ThemedIcon {
            color: Theme.secondary
            opacity: (parent.upward ? field.value < field.to : field.value > field.from) ? 1 : .42
            anchors.centerIn: parent
            width: 15
            height: 15
            source: "icons/homeRight.svg"
            rotation: parent.upward ? 0 : 180
        }
    }
    up.indicator: Arrow { upward: true }
    down.indicator: Arrow { upward: false }
}

import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: control
    implicitHeight: 32
    leftPadding: 10
    rightPadding: 26
    hoverEnabled: true
    palette: Theme.controlsPalette
    opacity: enabled ? 1 : .58
    ToolTip.visible: hovered && !popup.visible && contentItem.truncated
    ToolTip.text: displayText
    ToolTip.delay: 400
    contentItem: LabelText { text: control.displayText; font.pixelSize: 12 }
    indicator: ThemedIcon {
        width: 12; height: 12
        x: control.width - width - 8
        y: (control.height - height) / 2
        source: "icons/homeRight.svg"
        rotation: control.popup.visible ? -90 : 90
    }
    background: Rectangle {
        radius: Theme.controlRadius
        color: control.down ? Theme.pressed : control.hovered ? Theme.hover : Theme.inset
        border.color: control.visualFocus || control.popup.visible ? Theme.focus : control.hovered ? Theme.strongLine : Theme.line
    }
    popup: Popup {
        y: control.height + 3
        width: Math.max(control.width, 200)
        implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 320)
        topMargin: 6
        bottomMargin: 6
        leftMargin: 6
        rightMargin: 6
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            color: Theme.raised
            border.color: Theme.strongLine
            radius: Theme.controlRadius + 2
        }
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        width: control.popup.availableWidth
        implicitHeight: 31
        leftPadding: 9
        rightPadding: 9
        text: control.textAt(index)
        highlighted: control.highlightedIndex === index
        contentItem: LabelText {
            text: option.text
            font.pixelSize: 12
            font.weight: option.index === control.currentIndex ? Font.DemiBold : Font.Normal
        }
        ToolTip.visible: hovered && contentItem.truncated
        ToolTip.text: text
        background: Rectangle {
            radius: Theme.controlRadius - 1
            color: option.down ? Theme.pressed : option.highlighted || option.hovered ? Theme.hover : option.index === control.currentIndex ? Theme.control : "transparent"
        }
    }
}

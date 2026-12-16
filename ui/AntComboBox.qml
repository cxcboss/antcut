import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: control
    property var normalRolePopupOwner: null
    NormalRolePopupFence {
        target: control.normalRolePopupOwner && studio.normalRoleUiEnabled === true ? control.popup : null
        popupScope: control.normalRolePopupOwner
    }
    implicitHeight: Theme.controlSm
    leftPadding: 10
    rightPadding: 26
    hoverEnabled: enabled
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
        id: choices
        PopupEnter { target: choices }
        z: Theme.transientMenuLayer
        parent: Overlay.overlay
        popupType: Popup.Item
        property int edge: 8
        property int gap: 4
        property point ownerPosition: Qt.point(0, 0)
        property string ownerScope: ""
        modal: true
        dim: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: 4
        topMargin: edge
        bottomMargin: edge
        leftMargin: edge
        rightMargin: edge
        function positionForOwner() {
            if (!parent || !control.visible) return
            const point = control.mapToItem(parent, 0, 0)
            ownerPosition = point
            const maxWidth = Math.max(0, parent.width - 2 * edge)
            width = Math.min(Math.max(control.width, 200), maxWidth)
            x = Math.max(edge, Math.min(point.x, parent.width - edge - width))
            const above = point.y - edge - gap
            const below = parent.height - point.y - control.height - edge - gap
            const needed = Math.min(320, control.count * Theme.controlSm + 2 * padding)
            const down = below >= needed || below >= above
            height = Math.max(0, Math.min(needed, down ? below : above))
            y = down ? point.y + control.height + gap : point.y - gap - height
        }
        onAboutToShow: {
            ownerScope = typeof studio !== "undefined" ? studio.projectId : ""
            positionForOwner()
        }
        Connections {
            target: typeof studio !== "undefined" ? studio : null
            function onProjectChanged() {
                if (choices.visible && choices.ownerScope !== studio.projectId) choices.close()
            }
        }
        onOpened: positionForOwner()
        // A parent scroll or relayout may move the anchor without a direct x/y notification.
        // Only while this popup is open, close it if its owner has moved out from under it.
        Timer {
            interval: 80
            repeat: true
            running: choices.visible
            onTriggered: {
                if (!control.visible || !choices.parent) { choices.close(); return }
                const now = control.mapToItem(choices.parent, 0, 0)
                if (Math.abs(now.x - choices.ownerPosition.x) > 1 || Math.abs(now.y - choices.ownerPosition.y) > 1)
                    choices.close()
            }
        }
        Connections {
            target: control.Window.window
            function onWidthChanged() { if (choices.visible) choices.close() }
            function onHeightChanged() { if (choices.visible) choices.close() }
        }
        Connections {
            target: control
            function onVisibleChanged() { if (!control.visible) choices.close() }
            function onXChanged() { if (choices.visible) choices.positionForOwner() }
            function onYChanged() { if (choices.visible) choices.positionForOwner() }
            function onWidthChanged() { if (choices.visible) choices.positionForOwner() }
            function onHeightChanged() { if (choices.visible) choices.positionForOwner() }
        }
        contentItem: ListView {
            clip: true
            boundsBehavior: Flickable.StopAtBounds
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
        implicitHeight: Theme.controlSm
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

import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    required property var target
    property Item pointerArea: target
    property bool copyWhole: false
    readonly property bool selected: target.selectionStart !== target.selectionEnd
    readonly property bool editable: !target.readOnly

    function copy() {
        if (selected) {
            target.copy()
        } else if (copyWhole && target.length) {
            target.selectAll()
            target.copy()
            target.deselect()
        }
    }

    TapHandler {
        parent: root.pointerArea
        acceptedButtons: Qt.RightButton
        onTapped: (point, button) => {
            root.target.forceActiveFocus(Qt.MouseFocusReason)
            if (root.editable && !root.selected) {
                const at = root.target.positionAt(point.position.x, point.position.y)
                root.target.cursorPosition = at
            }
            const where = root.pointerArea.mapToItem(menu.parent, point.position.x, point.position.y)
            menu.popup(where.x, where.y)
        }
    }
    AntMenu {
        id: menu
        objectName: "textActionsMenu"
        parent: Overlay.overlay
        onClosed: if (root.target.visible) root.target.forceActiveFocus(Qt.MouseFocusReason)
        AntMenuItem { objectName: "copyTextAction"; text: "复制"; enabled: root.selected || (root.copyWhole && root.target.length > 0); onTriggered: root.copy() }
        AntMenuItem { text: "全选"; enabled: root.target.length > 0; onTriggered: root.target.selectAll() }
        AntMenuItem { text: "剪切"; visible: root.editable; enabled: root.selected; onTriggered: root.target.cut() }
        AntMenuItem { text: "粘贴"; visible: root.editable; enabled: root.target.canPaste; onTriggered: root.target.paste() }
        AntMenuItem {
            text: "删除"
            visible: root.editable
            enabled: root.selected
            onTriggered: root.target.remove(root.target.selectionStart, root.target.selectionEnd)
        }
    }
}

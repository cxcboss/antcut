import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    required property var target
    property Item pointerArea: target
    property bool copyWhole: false
    // Optional competing workspace popup. Nested consent text keeps null.
    property var popupOwner: null
    property string popupScope: ""
    Connections {
        target: typeof studio !== "undefined" ? studio : null
        function onProjectChanged() {
            if (menu.visible && root.popupScope !== studio.projectId) menu.close()
        }
    }
    onVisibleChanged: if (!visible) menu.close()
    Connections {
        target: root.target
        function onVisibleChanged() { if (!root.target.visible) menu.close() }
    }
    Connections {
        target: root.target.Window.window
        function onWidthChanged() { menu.close() }
        function onHeightChanged() { menu.close() }
    }
    readonly property bool selected: target.selectionStart !== target.selectionEnd
    readonly property bool editable: !target.readOnly
    readonly property var entries: editable ? [
        {title: "复制", key: "copy"}, {title: "全选", key: "select"}, {title: "剪切", key: "cut"},
        {title: "粘贴", key: "paste"}, {title: "删除", key: "delete"},
        {title: "撤销", key: "undo"}, {title: "重做", key: "redo"}
    ] : [{title: "复制", key: "copy"}, {title: "全选", key: "select"}]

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
            if (root.target.inputMethodComposing) return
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
        normalRolePopupOwner: root.popupOwner
        // Native platform menu where supported; Qt can fall back to the overlay.
        popupType: Popup.Native
        parent: Overlay.overlay
        onAboutToShow: root.popupScope = typeof studio !== "undefined" ? studio.projectId : ""
        height: Overlay.overlay ? Math.min(implicitHeight, Math.max(0, Overlay.overlay.height - 12)) : implicitHeight
        onClosed: if (root.target.visible && (typeof studio === "undefined" || root.popupScope === studio.projectId))
            root.target.forceActiveFocus(Qt.MouseFocusReason)
        Instantiator {
            model: root.entries
            onObjectAdded: (index, item) => menu.insertItem(index, item)
            onObjectRemoved: (index, item) => menu.removeItem(item)
            delegate: AntMenuItem {
                required property var modelData
                objectName: modelData.key + "TextAction"
                text: modelData.title
                enabled: modelData.key === "copy" ? root.selected || (root.copyWhole && root.target.length > 0)
                    : modelData.key === "select" ? root.target.length > 0
                    : modelData.key === "paste" ? root.target.canPaste
                    : modelData.key === "undo" ? root.target.canUndo
                    : modelData.key === "redo" ? root.target.canRedo : root.selected
                onTriggered: {
                    switch (modelData.key) {
                    case "copy": root.copy(); break
                    case "select": root.target.selectAll(); break
                    case "cut": root.target.cut(); break
                    case "paste": root.target.paste(); break
                    case "undo": root.target.undo(); break
                    case "redo": root.target.redo(); break
                    case "delete": root.target.remove(root.target.selectionStart, root.target.selectionEnd); break
                    }
                }
            }
        }
    }
}

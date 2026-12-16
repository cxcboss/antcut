import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    PopupEnter { target: menu }
    palette: Theme.controlsPalette
    padding: 4
    overlap: 0
    margins: 8
    modal: true
    dim: false
    z: Theme.transientMenuLayer
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    readonly property var ownerWindow: menu.parent ? menu.parent.Window.window : null
    property string ownerScope: ""
    // Only explicit owners compete with a normal draft approval. In
    // particular TextActions keeps native copy/menu behavior via null.
    property var normalRolePopupOwner: null
    NormalRolePopupFence {
        enabled: !!popupScope && (popupScope.watchBatchChoice === true ||
            (typeof studio !== "undefined" && !!studio && studio.normalRoleUiEnabled === true))
        target: enabled ? menu : null
        popupScope: menu.normalRolePopupOwner
    }
    property point anchorAtOpen: Qt.point(0, 0)
    implicitWidth: {
        let measured = 84
        for (let index = 0; index < count; ++index) {
            const entry = itemAt(index)
            if (entry && (!opened || entry.visible))
                measured = Math.max(measured, entry.implicitWidth)
        }
        return Math.min(measured + leftPadding + rightPadding, Theme.menuMaximumWidth,
                        Math.max(0, (ownerWindow?.width ?? Theme.menuMaximumWidth) - 16))
    }
    implicitHeight: Math.min(contentItem.implicitHeight + topPadding + bottomPadding,
                             Theme.menuMaximumHeight,
                             Math.max(0, (ownerWindow?.height ?? Theme.menuMaximumHeight) - 16))
    onAboutToShow: {
        ownerScope = typeof studio !== "undefined" ? studio.projectId : ""
        anchorAtOpen = menu.parent ? menu.parent.mapToItem(null, 0, 0) : Qt.point(0, 0)
    }
    Connections {
        target: menu.ownerWindow
        function onWidthChanged() { if (menu.visible) menu.close() }
        function onHeightChanged() { if (menu.visible) menu.close() }
    }
    Connections {
        target: typeof studio !== "undefined" ? studio : null
        function onProjectChanged() {
            if (menu.visible && menu.ownerScope !== studio.projectId) menu.close()
        }
    }
    Timer {
        running: menu.visible
        repeat: true
        interval: 80
        onTriggered: {
            // Anchor-owning item can move because an ancestor scrolls.
            if (!menu.parent || !menu.parent.visible) {menu.close(); return}
            const now = menu.parent.mapToItem(null, 0, 0)
            if (Math.abs(now.x - menu.anchorAtOpen.x) > 1 || Math.abs(now.y - menu.anchorAtOpen.y) > 1)
                menu.close()
        }
    }
    // Preserve Basic's native Menu content model/current-index keyboard semantics.
    contentItem: ListView {
        implicitHeight: contentHeight
        model: menu.contentModel
        currentIndex: menu.currentIndex
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ScrollIndicator.vertical: ScrollIndicator {}
    }
    background: Rectangle {
        color: Theme.raised
        radius: Theme.controlRadius + 2
        border.color: Theme.strongLine
    }
}

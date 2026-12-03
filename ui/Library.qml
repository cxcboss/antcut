import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    required property var host
    spacing: 7
    property string area: "全部项目"
    property string folderId: ""
    property string selectedId: ""
    property bool managedArea: ["批量任务", "本地记忆"].includes(area)
    readonly property bool viewingUsage: area === "用量统计"
    readonly property bool showProjects: !managedArea && !viewingUsage
    property bool trash: area === "最近删除"
    readonly property bool canReorder: showProjects && !trash && area !== "最近打开"
    readonly property string sortMode: area === "最近打开" ? "opened" : studio.projectSortMode
    readonly property var projectRows: {
        const query = search.text.toLowerCase()
        const rows = studio.projects.filter(p => (!!p.trashedAt === trash)
            && (!folderId || p.folderId === folderId)
            && (area !== "已收藏" || p.favorite) && p.name.toLowerCase().includes(query))
        if (sortMode === "opened")
            return rows.sort((a, b) => String(b.openedAt || b.updatedAt).localeCompare(String(a.openedAt || a.updatedAt)))
        if (sortMode === "name")
            return rows.sort((a, b) => a.name.localeCompare(b.name))
        if (sortMode === "manual") {
            const ranks = new Map(studio.manualProjectOrder.map((id, index) => [id, index]))
            return rows.sort((a, b) => (ranks.get(a.id) ?? ranks.size) - (ranks.get(b.id) ?? ranks.size))
        }
        return rows
    }
    property var selected: studio.projects.find(p => p.id === selectedId) || ({})
    property int insertSlot: -1
    property var dropPlan: null

    function folderName(id) {
        return (studio.folders.find(f => f.id === id) || {}).name || "本机草稿箱"
    }
    function projectDuration(p) {
        return p.durationMs ?? (p.clips || []).reduce((n, c) => Math.max(n, c.startMs + c.durationMs), 0)
    }
    function enter(name) {
        cancelLibraryDrag()
        folderId = ""
        area = name
        selectedId = ""
        managed.current = {}
    }
    function projectIndex(id) {
        return projectRows.findIndex(p => p.id === id)
    }
    function reorderProject(id, slot, restoreFocus) {
        const ids = projectRows.map(p => p.id)
        const source = ids.indexOf(id)
        if (!canReorder || source < 0 || slot < 0 || slot > ids.length || slot === source || slot === source + 1)
            return false
        ids.splice(source, 1)
        ids.splice(slot > source ? slot - 1 : slot, 0, id)
        studio.perform("reorderProjects", {projectIds: ids})
        if (restoreFocus) {
            Qt.callLater(() => {
                const next = projectIndex(id)
                if (next < 0) return
                projects.positionViewAtIndex(next, ListView.Contain)
                projects.forceLayout()
                projects.itemAtIndex(next)?.forceActiveFocus(Qt.TabFocusReason)
            })
        }
        return true
    }
    function reorderByStep(id, direction) {
        const index = projectIndex(id)
        if (index < 0 || index + direction < 0 || index + direction >= projectRows.length)
            return false
        return reorderProject(id, index + (direction < 0 ? -1 : 2), true)
    }
    function updateInsertSlot(y) {
        const source = projectIndex(dragVisual.referenceId)
        if (!canReorder || source < 0 || projects.count < 2) {
            insertSlot = -1
            return
        }
        const step = projects.rowHeight + projects.spacing
        const distance = y + projects.contentY - projects.originY
        const rowIndex = Math.max(0, Math.min(projects.count - 1, Math.floor((distance + projects.spacing / 2) / step)))
        const slot = rowIndex + (distance - rowIndex * step < projects.rowHeight / 2 ? 0 : 1)
        insertSlot = slot === source || slot === source + 1 ? -1 : slot
    }
    function trackLibraryDrag(handle) {
        if (!dragVisual.dragging || dragVisual.referenceId !== handle.referenceId)
            return
        const point = handle.mapToItem(dragVisual.parent, handle.mouseX, handle.mouseY)
        dragVisual.x = point.x
        dragVisual.y = point.y
    }
    function startLibraryDrag(handle) {
        if (dragVisual.dragging || !handle.canDrag || !dragVisual.parent)
            return
        settleMotion.stop()
        dragVisual.referenceId = handle.referenceId
        dragVisual.referenceKind = handle.referenceKind
        dragVisual.title = handle.title
        dragVisual.thumbnail = handle.thumbnail
        dragVisual.origin = handle.mapToItem(dragVisual.parent, handle.pressX, handle.pressY)
        dragVisual.x = dragVisual.origin.x
        dragVisual.y = dragVisual.origin.y
        dragVisual.opacity = 1
        dropPlan = null
        dragVisual.visible = true
        dragVisual.dragging = true
        trackLibraryDrag(handle)
        if (!Theme.reduceMotion)
            liftMotion.restart()
    }
    function dismissLibraryDrag(point) {
        if (Theme.reduceMotion)
            dragVisual.visible = false
        else {
            settleX.to = point.x
            settleY.to = point.y
            settleMotion.restart()
        }
    }
    function cancelLibraryDrag() {
        if (!dragVisual.dragging)
            return
        dragVisual.Drag.cancel()
        dragVisual.dragging = false
        insertSlot = -1
        dropPlan = null
        dismissLibraryDrag(dragVisual.origin)
    }
    function releaseLibraryDrag(id) {
        if (!dragVisual.dragging || dragVisual.referenceId !== id)
            return
        const accepted = dragVisual.Drag.drop() !== Qt.IgnoreAction
        dragVisual.dragging = false
        insertSlot = -1
        const plan = dropPlan
        dropPlan = null
        if (!accepted) {
            dismissLibraryDrag(dragVisual.origin)
        } else if (plan?.folderId) {
            studio.perform("moveProject", {projectId: id, folderId: plan.folderId})
            const moved = studio.projects.find(p => p.id === id)?.folderId === plan.folderId
            dismissLibraryDrag(moved ? plan.point : dragVisual.origin)
        } else if (plan?.slot >= 0) {
            const from = Qt.point(dragVisual.x, dragVisual.y)
            reorderProject(id, plan.slot, false)
            Qt.callLater(() => {
                if (!dragVisual.visible || dragVisual.dragging) return
                projects.forceLayout()
                const row = projects.itemAtIndex(projectIndex(id))
                const destination = row ? row.mapToItem(dragVisual.parent, Math.min(55, row.width / 2), 8) : from
                dismissLibraryDrag(destination)
            })
        } else {
            // The existing assistant attachment drop keeps the pointer as the destination.
            dismissLibraryDrag(Qt.point(dragVisual.x, dragVisual.y))
        }
    }
    component LibraryDragHandle: MouseArea {
        id: handle
        required property string referenceKind
        required property string referenceId
        required property string title
        property string thumbnail: ""
        property bool canDrag: true
        property real pressX: 0
        property real pressY: 0
        signal picked()
        hoverEnabled: true
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.ArrowCursor
        drag.target: canDrag ? pointer : null
        drag.smoothed: false
        drag.onActiveChanged: if (drag.active) root.startLibraryDrag(handle)
        onPressed: mouse => {
            pressX = mouse.x
            pressY = mouse.y
            pointer.x = mouse.x
            pointer.y = mouse.y
            picked()
        }
        onPositionChanged: if (drag.active) root.trackLibraryDrag(handle)
        onReleased: root.releaseLibraryDrag(referenceId)
        onCanceled: if (dragVisual.referenceId === referenceId) root.cancelLibraryDrag()
        Item { id: pointer }
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: dragVisual.dragging
        onActivated: root.cancelLibraryDrag()
    }
    Item {
        id: dragVisual
        objectName: "libraryDragPreview"
        parent: root.Window.window ? root.Window.window.contentItem : null
        z: 50
        visible: false
        Accessible.ignored: true
        property string referenceId: ""
        property string referenceKind: ""
        property string title: ""
        property string thumbnail: ""
        property point origin
        property bool dragging: false
        Drag.active: dragging
        Drag.source: dragVisual
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction
        Rectangle {
            id: dragCard
            x: dragVisual.x + width + 12 > (dragVisual.parent?.width ?? 0) ? -width - 12 : 12
            y: dragVisual.y + height + 8 > (dragVisual.parent?.height ?? 0) ? -height - 8 : 8
            width: Math.min(230, dragTitle.implicitWidth + 64)
            height: 43
            radius: 8
            color: Theme.raised
            border.color: Theme.focus
            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 3
                anchors.bottomMargin: -3
                z: -1
                radius: parent.radius
                color: Qt.rgba(0, 0, 0, Theme.dark ? .32 : .12)
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 10
                spacing: 8
                Rectangle {
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 26
                    color: Theme.inset
                    radius: 4
                    clip: true
                    ThemedIcon {
                        anchors.centerIn: parent
                        width: dragVisual.referenceKind === "folder" ? 27 : 15
                        height: width
                        color: dragVisual.referenceKind === "folder" ? "transparent" : Theme.secondary
                        source: dragVisual.referenceKind === "folder"
                            ? (Theme.dark ? "icons/libraryFolderDark.svg" : "icons/libraryFolder.svg")
                            : "icons/editFilm.svg"
                    }
                    Image {
                        anchors.fill: parent
                        source: dragVisual.thumbnail
                        fillMode: Image.PreserveAspectCrop
                    }
                }
                LabelText {
                    id: dragTitle
                    Layout.fillWidth: true
                    text: dragVisual.title
                    font.weight: Font.DemiBold
                }
            }
        }
        NumberAnimation {
            id: liftMotion
            target: dragCard
            property: "scale"
            from: .96
            to: 1
            duration: 110
            easing.type: Easing.OutCubic
        }
        ParallelAnimation {
            id: settleMotion
            NumberAnimation { id: settleX; target: dragVisual; property: "x"; duration: 190; easing.type: Easing.OutBack }
            NumberAnimation { id: settleY; target: dragVisual; property: "y"; duration: 190; easing.type: Easing.OutBack }
            SequentialAnimation {
                PauseAnimation { duration: 65 }
                NumberAnimation { target: dragVisual; property: "opacity"; to: 0; duration: 125 }
            }
            onFinished: dragVisual.visible = false
        }
        Connections {
            target: Theme
            function onReduceMotionChanged() {
                if (!Theme.reduceMotion) return
                liftMotion.stop()
                dragCard.scale = 1
                if (settleMotion.running) {
                    settleMotion.stop()
                    dragVisual.visible = false
                }
            }
        }
    }
    component Nav: ActionButton {
        required property string name
        text: name
        plain: true
        active: root.area === name && !root.folderId
        Layout.fillWidth: true
        contentItem: RowLayout {
            spacing: 9
            Item {
                Layout.leftMargin: 9
                Layout.preferredWidth: 15
                Layout.preferredHeight: 15
                ThemedIcon {
                    anchors.fill: parent
                    visible: parent.parent.parent.glyph !== "grid"
                    source: visible ? "icons/" + parent.parent.parent.glyph + ".svg" : ""
                }
                Grid {
                    anchors.centerIn: parent
                    visible: parent.parent.parent.glyph === "grid"
                    columns: 2
                    spacing: 2
                    Repeater {
                        model: 4
                        Rectangle {
                            width: 5
                            height: 5
                            color: "transparent"
                            border.color: Theme.strongLine
                            radius: 1
                        }
                    }
                }
            }
            LabelText {
                text: name
                Layout.fillWidth: true
            }
        }
        onClicked: root.enter(name)
    }
    Panel {
        Layout.preferredWidth: Math.max(143, root.width * .128)
        Layout.fillHeight: true
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 5
            LabelText {
                text: "资料库"
                color: Theme.secondary
                font.pixelSize: 11
                Layout.margins: 5
            }
            Nav {
                name: "全部项目"
                glyph: "grid"
            }
            Nav {
                name: "最近打开"
                glyph: "homeClock"
            }
            Nav {
                name: "已收藏"
                glyph: "homeBookmark"
            }
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: Theme.line
                Layout.topMargin: 10
                Layout.bottomMargin: 6
            }
            LabelText {
                text: "位置"
                color: Theme.secondary
                font.pixelSize: 11
                Layout.margins: 5
            }
            Nav {
                name: "本机草稿箱"
                glyph: "homeFolder"
            }
            Nav {
                name: "批量任务"
                glyph: "home6"
            }
            Nav {
                name: "用量统计"
                glyph: "homeList"
            }
            Nav {
                name: "本地记忆"
                glyph: "home7"
            }
            Item {
                Layout.fillHeight: true
            }
            Nav {
                name: "最近删除"
                glyph: "homeTrash"
            }
            ActionButton {
                text: "素材目录"
                glyph: "homeFolder"
                plain: true
                onClicked: root.host.showManager("素材目录")
            }
            ActionButton {
                text: "模型连接"
                glyph: "editTune"
                plain: true
                onClicked: root.host.showManager("模型连接")
            }
            ActionButton {
                text: "剪辑风格"
                glyph: "editStack"
                plain: true
                onClicked: root.host.showManager("剪辑风格")
            }
            LabelText {
                text: "项目保存在此设备"
                color: Theme.secondary
                font.pixelSize: 10
                Layout.margins: 5
            }
        }
    }
    Panel {
        Layout.fillWidth: true
        Layout.fillHeight: true
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Math.max(12, Math.min(22, root.width * .015))
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                ActionButton {
                    visible: !!root.folderId
                    text: "‹"
                    onClicked: root.folderId = ""
                }
                LabelText {
                    Layout.fillWidth: true
                    text: root.folderId ? root.folderName(root.folderId) : root.area
                    font.pixelSize: 23
                    font.weight: Font.DemiBold
                }
                AntField {
                    id: search
                    objectName: "libraryProjectSearch"
                    glyph: "homeSearch"
                    visible: root.showProjects
                    Layout.preferredWidth: Math.min(185, root.width * .14)
                    placeholderText: "搜索项目"
                    selectByMouse: true
                    implicitHeight: 32
                }
                ActionButton {
                    visible: root.showProjects
                    primary: true
                    text: "新建项目"
                    glyph: "homePlus"
                    onClicked: root.host.newProject()
                }
            }
            Loader {
                active: root.viewingUsage
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: Component { UsagePage {} }
            }
            Manager {
                id: managed
                host: root.host
                visible: root.managedArea
                section: root.area
                Layout.fillHeight: true
                Layout.fillWidth: true
            }
            RowLayout {
                visible: root.showProjects && !root.trash && !root.folderId && root.area !== "已收藏"
                Layout.fillWidth: true
                LabelText {
                    text: "文件夹"
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                ActionButton {
                    text: "新建文件夹"
                    glyph: "editPlus1"
                    plain: true
                    onClicked: root.host.prompt("新建文件夹", "", name => studio.perform("addFolder", {
                                                                                        name: name
                                                                                    }))
                }
            }
            ListView {
                id: folderList
                visible: root.showProjects && !root.trash && !root.folderId && root.area !== "已收藏" && count > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 66
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: studio.folders
                delegate: Rectangle {
                    id: folderTile
                    required property var modelData
                    objectName: "libraryFolder-" + modelData.id
                    readonly property bool dropHighlighted: folderDrop.containsDrag
                    width: Math.min(230, Math.max(145, folderList.width * .32))
                    height: 60
                    opacity: dragVisual.visible && dragVisual.referenceKind === "folder"
                             && dragVisual.referenceId === modelData.id ? .44 : 1
                    color: dropHighlighted ? Theme.selected
                        : folderMouse.pressed ? Theme.pressed : folderMouse.containsMouse ? Theme.hover : Theme.inset
                    radius: 8
                    border.color: dropHighlighted ? Theme.focus : Theme.line
                    border.width: dropHighlighted ? 2 : 1
                    Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 100 } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        ThemedIcon {
                            color: "transparent"
                            source: Theme.dark ? "icons/libraryFolderDark.svg" : "icons/libraryFolder.svg"
                            Layout.preferredWidth: 32
                            Layout.preferredHeight: 30
                        }
                        ColumnLayout {
                            spacing: 3
                            Layout.fillWidth: true
                            LabelText {
                                text: folderTile.modelData.name
                                Layout.fillWidth: true
                                font.weight: Font.DemiBold
                            }
                            LabelText {
                                text: studio.projects.filter(p => !p.trashedAt && p.folderId === folderTile.modelData.id).length
                                      + " 个项目"
                                color: Theme.secondary
                                font.pixelSize: 10
                            }
                        }
                        ThemedIcon {
                            source: "icons/homeRight.svg"
                            Layout.preferredWidth: 10
                            Layout.preferredHeight: 10
                        }
                    }
                    LibraryDragHandle {
                        id: folderMouse
                        anchors.fill: parent
                        referenceKind: "folder"
                        referenceId: folderTile.modelData.id
                        title: folderTile.modelData.name
                        onClicked: root.folderId = folderTile.modelData.id
                    }
                    DropArea {
                        id: folderDrop
                        anchors.fill: parent
                        function accepts(event) {
                            return event.source === dragVisual && dragVisual.referenceKind === "project"
                                && root.projectRows.find(p => p.id === dragVisual.referenceId)?.folderId !== folderTile.modelData.id
                        }
                        onEntered: event => event.accepted = accepts(event)
                        onDropped: event => {
                            if (!accepts(event)) return
                            root.dropPlan = {folderId: folderTile.modelData.id,
                                             point: folderTile.mapToItem(dragVisual.parent, 20, 2)}
                            event.acceptProposedAction()
                        }
                    }
                }
            }
            RowLayout {
                visible: root.showProjects
                Layout.fillWidth: true
                LabelText {
                    text: "项目"
                    font.weight: Font.DemiBold
                }
                LabelText {
                    text: projects.count + " 个项目"
                    color: Theme.secondary
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }
                ActionButton {
                    objectName: "projectDetailsButton"
                    text: "项目详情"
                    enabled: !!root.selectedId
                    onClicked: detailsDialog.open()
                }
                ActionButton {
                    id: sortButton
                    objectName: "librarySort"
                    visible: root.area !== "最近打开"
                    text: root.sortMode === "name" ? "按名称排序"
                        : root.sortMode === "manual" ? "自定义排序" : "按修改时间排序"
                    glyph: "homeList"
                    onClicked: projectSortMenu.popup(sortButton, 0, sortButton.height + 4)
                    AntMenu {
                        id: projectSortMenu
                        popupType: Popup.Item
                        ButtonGroup { id: librarySortChoices }
                        AntMenuItem {
                            objectName: "librarySort-modified"
                            text: "按修改时间排序"
                            checkable: true
                            ButtonGroup.group: librarySortChoices
                            checked: root.sortMode === "modified"
                            onTriggered: studio.perform("setProjectSort", {mode: "modified"})
                        }
                        AntMenuItem {
                            objectName: "librarySort-name"
                            text: "按名称排序"
                            checkable: true
                            ButtonGroup.group: librarySortChoices
                            checked: root.sortMode === "name"
                            onTriggered: studio.perform("setProjectSort", {mode: "name"})
                        }
                        AntMenuItem {
                            objectName: "librarySort-manual"
                            text: "自定义排序"
                            checkable: true
                            ButtonGroup.group: librarySortChoices
                            checked: root.sortMode === "manual"
                            onTriggered: studio.perform("setProjectSort", {mode: "manual"})
                        }
                    }
                }
            }
            Rectangle {
                visible: root.showProjects
                Layout.fillWidth: true
                height: 28
                radius: 5
                color: Theme.inset
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 35
                    LabelText {
                        text: "项目名称"
                        Layout.fillWidth: true
                        font.pixelSize: 11
                    }
                    LabelText {
                        text: "所在文件夹"
                        Layout.preferredWidth: parent.width * .18
                        font.pixelSize: 11
                    }
                    LabelText {
                        text: "修改时间"
                        Layout.preferredWidth: parent.width * .17
                        font.pixelSize: 11
                    }
                    LabelText {
                        text: "时长"
                        Layout.preferredWidth: 48
                        font.pixelSize: 11
                    }
                }
            }
            ListView {
                id: projects
                objectName: "libraryProjectList"
                readonly property real rowHeight: 52
                visible: root.showProjects
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                spacing: 3
                model: root.projectRows
                DropArea {
                    id: projectDrop
                    parent: projects
                    anchors.fill: parent
                    property real pointerY: 0
                    onEntered: event => {
                        event.accepted = root.canReorder && event.source === dragVisual
                            && dragVisual.referenceKind === "project"
                        if (!event.accepted) return
                        pointerY = event.y
                        root.updateInsertSlot(pointerY)
                    }
                    onPositionChanged: event => {
                        pointerY = event.y
                        root.updateInsertSlot(pointerY)
                    }
                    onExited: root.insertSlot = -1
                    onDropped: event => {
                        if (root.insertSlot < 0) return
                        root.dropPlan = {slot: root.insertSlot}
                        event.acceptProposedAction()
                    }
                    Timer {
                        interval: 16
                        repeat: true
                        running: dragVisual.dragging && projectDrop.containsDrag && projects.contentHeight > projects.height
                            && (projectDrop.pointerY < 24 || projectDrop.pointerY > projects.height - 24)
                        onTriggered: {
                            const top = projects.originY
                            const bottom = top + projects.contentHeight - projects.height
                            projects.contentY = Math.max(top, Math.min(bottom,
                                projects.contentY + (projectDrop.pointerY < 24 ? -6 : 6)))
                            root.updateInsertSlot(projectDrop.pointerY)
                        }
                    }
                }
                Rectangle {
                    id: insertMarker
                    objectName: "libraryInsertionMarker"
                    parent: projects
                    z: 2
                    visible: root.insertSlot >= 0 && dragVisual.dragging
                    x: 6
                    y: Math.max(0, Math.min(projects.height - height,
                        projects.originY - projects.contentY + root.insertSlot * (projects.rowHeight + projects.spacing)
                        - projects.spacing / 2 - height / 2))
                    width: projects.width - 12
                    height: 2
                    radius: 1
                    color: Theme.focus
                    Accessible.ignored: true
                }
                LabelText {
                    anchors.centerIn: parent
                    visible: projects.count === 0
                    text: search.text ? "没有匹配的项目" : root.area === "已收藏" ? "暂无收藏项目" : "暂无项目"
                    color: Theme.secondary
                }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "libraryProject-" + modelData.id
                    readonly property string thumbnail: modelData.thumbnail || ""
                    width: ListView.view.width
                    height: projects.rowHeight
                    radius: 6
                    opacity: dragVisual.visible && dragVisual.referenceKind === "project"
                             && dragVisual.referenceId === modelData.id ? .44 : 1
                    color: rowMouse.pressed && !dragVisual.dragging ? Theme.pressed
                        : root.selectedId === modelData.id ? Theme.selected
                        : rowMouse.containsMouse ? Theme.hover : "transparent"
                    activeFocusOnTab: true
                    border.color: activeFocus ? Theme.focus : "transparent"
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.selected: root.selectedId === modelData.id
                    Accessible.onPressAction: root.selectedId = modelData.id
                    Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 100 } }
                    Keys.onPressed: event => {
                        if (event.modifiers === Qt.AltModifier && (event.key === Qt.Key_Up || event.key === Qt.Key_Down))
                            event.accepted = root.reorderByStep(modelData.id, event.key === Qt.Key_Up ? -1 : 1)
                        else if (event.modifiers === Qt.NoModifier && !root.trash
                                 && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                            studio.openProject(modelData.id)
                            event.accepted = true
                        }
                    }
                    LibraryDragHandle {
                        id: rowMouse
                        anchors.fill: parent
                        referenceKind: "project"
                        referenceId: row.modelData.id
                        title: row.modelData.name
                        thumbnail: row.thumbnail
                        onPicked: {
                            root.selectedId = row.modelData.id
                            row.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        onDoubleClicked: if (!root.trash) studio.openProject(row.modelData.id)
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 6
                        Rectangle {
                            width: 44
                            height: 31
                            radius: 4
                            color: Theme.inset
                            ThemedIcon {
                                anchors.centerIn: parent
                                width: 16
                                height: 16
                                source: "icons/editFilm.svg"
                            }
                            Image {
                                anchors.fill: parent
                                source: row.thumbnail
                                fillMode: Image.PreserveAspectCrop
                                clip: true
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            LabelText {
                                text: row.modelData.name
                                Layout.fillWidth: true
                                font.weight: Font.DemiBold
                            }
                            LabelText {
                                text: row.modelData.width + " × " + row.modelData.height
                                font.pixelSize: 10
                                color: Theme.secondary
                            }
                        }
                        LabelText {
                            text: root.folderName(row.modelData.folderId)
                            Layout.preferredWidth: parent.width * .16
                            font.pixelSize: 11
                        }
                        LabelText {
                            text: Qt.formatDateTime(new Date(row.modelData.updatedAt), "MM-dd hh:mm")
                            Layout.preferredWidth: parent.width * .15
                            font.pixelSize: 11
                        }
                        LabelText {
                            text: root.host.formatTime(root.projectDuration(row.modelData))
                            Layout.preferredWidth: 42
                            font.pixelSize: 11
                        }
                        ActionButton {
                            glyph: "homeMore"
                            plain: true
                            hint: "项目操作"
                            onClicked: {
                                root.selectedId = row.modelData.id
                                opts.popup()
                            }
                            AntMenu {
                                id: opts
                                AntMenuItem {
                                    visible: !root.trash
                                    text: "打开项目"
                                    onTriggered: studio.openProject(row.modelData.id)
                                }
                                AntMenuItem {
                                    visible: !root.trash
                                    text: "添加到对话"
                                    onTriggered: studio.attachProject(row.modelData.id)
                                }
                                AntMenuItem {
                                    visible: !root.trash
                                    text: row.modelData.favorite ? "取消收藏" : "收藏"
                                    onTriggered: studio.perform("favorite", {
                                                                    projectId: row.modelData.id
                                                                })
                                }
                                AntMenuItem {
                                    visible: root.canReorder
                                    enabled: row.index > 0
                                    text: "上移"
                                    onTriggered: root.reorderByStep(row.modelData.id, -1)
                                }
                                AntMenuItem {
                                    visible: root.canReorder
                                    enabled: row.index < projects.count - 1
                                    text: "下移"
                                    onTriggered: root.reorderByStep(row.modelData.id, 1)
                                }
                                AntMenuItem {
                                    text: root.trash ? "恢复项目" : "移到最近删除"
                                    onTriggered: studio.perform(root.trash ? "restoreProject" : "trashProject", {
                                                                    projectId: row.modelData.id
                                                                })
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Chat {
        objectName: "projectLibraryChat"
        visible: root.showProjects
        Layout.preferredWidth: Math.max(298, Math.min(470, root.width * .32))
        Layout.fillHeight: true
        host: root.host
        projectChat: false
    }
    LibraryDetails {
        visible: managed.visible
        Layout.preferredWidth: Math.max(226, root.width * .25)
        Layout.fillHeight: true
        host: root.host
        manager: managed
    }
    AntDialog {
        id: detailsDialog
        objectName: "projectDetailsDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "项目详情"
        width: 338
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 14
            RowLayout {
                Layout.fillWidth: true
                LabelText {
                    text: root.selected.name || ""
                    elide: Text.ElideRight
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                ActionButton {
                    glyph: "homeBookmark"
                    active: !!root.selected.favorite
                    enabled: !!root.selected.id
                    plain: true
                    hint: "收藏项目"
                    onClicked: studio.perform("favorite", {
                                                  projectId: root.selectedId
                                              })
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: width * .58
                radius: 6
                color: Theme.inset
                ThemedIcon {
                    anchors.centerIn: parent
                    width: 26
                    height: 26
                    source: "icons/editFilm.svg"
                }
                Image {
                    anchors.fill: parent
                    source: root.selected.thumbnail || ((root.selected.assets || []).find(a => a.thumbnail)
                                                        || {}).thumbnail || ""
                    fillMode: Image.PreserveAspectCrop
                    clip: true
                }
            }
            ActionButton {
                Layout.fillWidth: true
                primary: true
                enabled: !!root.selected.id
                text: root.trash ? "恢复项目" : "打开项目"
                glyph: root.trash ? "" : "homeFilm"
                onClicked: {
                    if (root.trash) studio.perform("restoreProject", {projectId: root.selectedId})
                    else studio.openProject(root.selectedId)
                    detailsDialog.close()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: Theme.line
            }
            LabelText {
                text: "文件信息"
                font.weight: Font.DemiBold
            }
            Repeater {
                model: [["所在文件夹", root.selected.id ? root.folderName(root.selected.folderId) : "—"], ["分辨率",
                                                                                                      root.selected.id
                                                                                                      ? root.selected.width
                                                                                                        + " × " + root.selected.height :
                                                                                                        "—"], ["帧率",
                                                                                                               root.selected.id
                                                                                                               ? root.selected.fps
                                                                                                                 + " fps" :
                                                                                                                 "—"], ["时长",
                                                                                                                        root.selected.id
                                                                                                                        ? root.host.formatTime(
                                                                                                                              root.projectDuration(
                                                                                                                                  root.selected)) :
                                                                                                                          "—"]]
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    LabelText {
                        text: modelData[0]
                        color: Theme.secondary
                        font.pixelSize: 11
                        Layout.preferredWidth: 66
                    }
                    LabelText {
                        text: modelData[1]
                        Layout.fillWidth: true
                        font.pixelSize: 11
                    }
                }
            }
            AntComboBox {
                visible: !!root.selected.id && !root.trash
                Layout.fillWidth: true
                model: [
                    {
                        name: "本机草稿箱",
                        id: ""
                    }
                ].concat(studio.folders)
                textRole: "name"
                displayText: "移动到文件夹"
                onActivated: i => studio.perform("moveProject", {
                                                     projectId: root.selectedId,
                                                     folderId: model[i].id
                                                 })
            }
        }
    }
}

import "JobState.js" as JobState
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
    property var selectionKeys: []
    readonly property var selectedKeys: new Set(selectionKeys)
    property string selectionAnchor: ""
    readonly property bool managedArea: area === "批量任务"
    readonly property bool viewingUsage: area === "用量统计"
    readonly property bool viewingExports: area === "导出"
    readonly property bool showProjects: !managedArea && !viewingUsage && !viewingExports
    property bool trash: area === "最近删除"
    readonly property bool canReorder: showProjects && !trash
    readonly property string sortMode: studio.projectSortMode
    property var catalog: ({projects: [], folders: [], byId: new Map(), folderCounts: new Map(), folderNames: new Map()})
    property var projectJobStates: ({})
    property bool ready: false
    readonly property bool browsingProjects: ready && visible && showProjects
    Component.onCompleted: ready = true
    onBrowsingProjectsChanged: if (browsingProjects) {
        refreshCatalog()
        refreshProjectJobs()
    }
    onSortModeChanged: if (browsingProjects && sortMode === "opened") refreshCatalog()
    onTrashChanged: if (browsingProjects) refreshProjectJobs()
    Connections {
        target: studio
        enabled: root.browsingProjects
        function onLibraryChanged() { root.refreshCatalog() }
        function onJobsChanged() { root.refreshProjectJobs() }
    }
    function refreshCatalog() {
        const snapshot = studio.projectLibraryState(catalog.stamp || "")
        if (!snapshot.stamp) return
        const {projects, folders} = snapshot
        const byId = new Map()
        const counts = new Map()
        const names = new Map()
        for (const project of projects) {
            byId.set(project.id, project)
            if (project.folderId && !project.trashedAt)
                counts.set(project.folderId, (counts.get(project.folderId) || 0) + 1)
        }
        for (const folder of folders) names.set(folder.id, folder.name)
        catalog = {projects, folders, byId, folderCounts: counts, folderNames: names, stamp: snapshot.stamp}
    }
    function refreshProjectJobs() {
        projectJobStates = trash ? ({}) : studio.projectJobStates()
    }
    readonly property var projectRows: {
        const query = search.text.toLowerCase()
        const rows = catalog.projects.filter(p => (!!p.trashedAt === trash)
            && (!folderId || p.folderId === folderId) && p.name.toLowerCase().includes(query))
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
    readonly property var selected: detailsDialog.visible ? catalog.byId.get(selectedId) || ({}) : ({})
    property int insertSlot: -1
    property var dropPlan: null

    function folderName(id) {
        return catalog.folderNames.get(id) || "—"
    }
    function projectDuration(p) {
        return p.durationMs ?? (p.clips || []).reduce((n, c) => Math.max(n, c.startMs + c.durationMs), 0)
    }
    function enter(name) {
        cancelLibraryDrag()
        folderId = ""
        area = name
        resetSelection()
        if (showProjects) projects.forceActiveFocus()
    }
    function enterFolder(id) {
        resetSelection()
        folderId = id
    }
    function resetSelection() {
        selectionKeys = []
        selectionAnchor = ""
        selectedId = ""
    }
    property bool gridMode: false
    property var openedGroup: []
    onVisibleChanged: if (visible) openedGroup = []
    readonly property var pickedIds: selectionKeys.filter(k => k.startsWith("project/")).map(k => k.slice(8))
    function openGroup(ids) {
        openedGroup = ids.map(id => ({id, name: catalog.byId.get(id)?.name || ""}))
        if (ids.length) studio.openProjectFromLibrary(ids[0])
    }
    function openOne(id) {
        if (trash) {
            restoreOpen.target = id
            restoreOpen.open()
        } else {
            resetSelection()
            openGroup([id])
        }
    }
    function selectAllProjects() {
        selectionKeys = projectRows.map(p => "project/" + p.id)
        selectionAnchor = selectionKeys[0] || ""
        selectedId = projectRows[0]?.id || ""
        projects.forceActiveFocus()
    }
    function removeProjects(ids) {
        if (!ids.length) return
        if (!trash) studio.changeLibraryProjects("trashProject", ids)
        else {
            permanent.targets = ids.slice()
            permanent.open()
        }
    }
    function shiftGroup(direction) {
        const ids = projectRows.map(p => p.id)
        const chosen = new Set(pickedIds)
        for (let i = direction < 0 ? 1 : ids.length - 2; i >= 0 && i < ids.length; i -= direction) {
            const j = i + direction
            if (chosen.has(ids[i]) && !chosen.has(ids[j])) {
                const other = ids[j]
                ids[j] = ids[i]
                ids[i] = other
            }
        }
        studio.perform("reorderProjects", {projectIds: ids})
    }
    function showOptions(id, anchor, x, y) {
        if (!selectedKeys.has("project/" + id)) chooseReference("project",id,0,false)
        else selectedId = id
        const menu = trash ? restoreMenu : projectOptions
        menu.popup(anchor,x,y)
    }
    readonly property bool allowProjectKeys: browsingProjects && !dragVisual.dragging &&
        !search.activeFocus && !projectOptions.visible && !restoreMenu.visible &&
        !projectSortMenu.visible && !permanent.visible && !restoreOpen.visible && !detailsDialog.visible &&
        !root.host.editorObscured && !root.host.editing &&
        (!root.Window.window?.activeFocusItem || root.Window.window?.activeFocusItem === root.Window.window.contentItem ||
         root.Window.window?.activeFocusItem === root || root.isLibraryControl(root.Window.window?.activeFocusItem))
    function isLibraryControl(item) {
        for (let p=item; p; p=p.parent) {
            if (p.cursorPosition !== undefined && p.readOnly !== undefined) return false
            if (p === root) return true
        }
        return false
    }
    Shortcut {
        sequences: [StandardKey.SelectAll]
        enabled: root.allowProjectKeys
        onActivated: root.selectAllProjects()
    }
    Shortcut {
        sequences: Qt.platform.os === "osx" ? ["Backspace", "Delete", "Ctrl+Backspace"] : ["Delete"]
        autoRepeat: false
        enabled: root.allowProjectKeys && root.pickedIds.length > 0
        onActivated: root.removeProjects(root.pickedIds)
    }
    function visibleKeys() {
        const folders = folderList?.visible ? catalog.folders.map(f => "folder/" + f.id) : []
        return folders.concat(projectRows.map(p => "project/" + p.id))
    }
    function reference(kind, id) { return kind + "/" + id }
    function chooseReference(kind, id, modifiers, preserveGroup) {
        const key = reference(kind, id)
        if (modifiers & Qt.ShiftModifier) {
            const keys = visibleKeys()
            const start = keys.indexOf(selectionAnchor)
            const end = keys.indexOf(key)
            selectionKeys = start < 0 || end < 0 ? [key]
                : keys.slice(Math.min(start, end), Math.max(start, end) + 1)
        } else if (modifiers & (Qt.ControlModifier | Qt.MetaModifier)) {
            selectionKeys = selectionKeys.includes(key) ? selectionKeys.filter(k => k !== key) : selectionKeys.concat(key)
            selectionAnchor = key
        } else if (!preserveGroup || !selectedKeys.has(key)) {
            if (selectionKeys.length !== 1 || !selectedKeys.has(key)) selectionKeys = [key]
            selectionAnchor = key
        }
        selectedId = kind === "project" && selectionKeys.includes(key) ? id :
            (selectionKeys.find(k => k.startsWith("project/")) || "").slice(8)
    }
    function librarySelectionKey(event, kind, id) {
        if (event.matches(StandardKey.SelectAll)) {
            selectAllProjects()
            return true
        }
        const added = event.modifiers & (Qt.ControlModifier | Qt.MetaModifier)
        if (event.key === Qt.Key_Space && added) {
            chooseReference(kind, id, event.modifiers, false)
            return true
        }
        if (event.modifiers & (Qt.AltModifier | Qt.ControlModifier | Qt.MetaModifier)) return false
        const horizontal = kind === "folder" || gridMode
        const step = kind === "project" ? projects.columns : 1
        const direction = event.key === Qt.Key_Up ? -step : event.key === Qt.Key_Down ? step :
                          horizontal && event.key === Qt.Key_Left ? -1 : horizontal && event.key === Qt.Key_Right ? 1 : 0
        if (!direction) return false
        const entries = visibleKeys()
        const target = entries[entries.indexOf(reference(kind, id)) + direction]
        if (!target) return false
        const [targetKind, targetId] = target.split("/")
        chooseReference(targetKind, targetId, event.modifiers, false)
        const list = targetKind === "folder" ? folderList : projects
        const index = targetKind === "folder" ? catalog.folders.findIndex(f => f.id === targetId) : projectIndex(targetId)
        list.positionViewAtIndex(index, ListView.Contain)
        list.forceLayout()
        list.itemAtIndex(index)?.forceActiveFocus(Qt.TabFocusReason)
        return true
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
    function updateInsertSlot(y, x) {
        const source = projectIndex(dragVisual.referenceId)
        if (!canReorder || source < 0 || projects.count < 2) {
            insertSlot = -1
            return
        }
        const step = projects.cellHeight
        const distance = y + projects.contentY - projects.originY
        const rowIndex = Math.max(0, Math.min(projects.count - 1, Math.floor(distance / step)))
        const slot = gridMode
            ? Math.min(projects.count, rowIndex * projects.columns + Math.max(0,Math.round(x / projects.cellWidth)))
            : rowIndex + (distance - rowIndex * step < projects.rowHeight / 2 ? 0 : 1)
        insertSlot = dragVisual.referenceItems.length === 1 && (slot === source || slot === source + 1) ? -1 : slot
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
        const key = reference(handle.referenceKind, handle.referenceId)
        const keys = selectedKeys.has(key) && selectionKeys.length > 1 ? visibleKeys().filter(k => selectedKeys.has(k)) : [key]
        dragVisual.referenceItems = keys.map(k => {
            const [kind, id] = k.split("/")
            return {kind, id}
        })
        dragVisual.title = keys.length > 1 ? keys.length + " 个项目或文件夹" : handle.title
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
            for (const item of dragVisual.referenceItems)
                if (catalog.byId.get(item.id)?.folderId !== plan.folderId)
                    studio.perform("moveProject", {projectId: item.id, folderId: plan.folderId})
            const moved = dragVisual.referenceItems.every(item => catalog.byId.get(item.id)?.folderId === plan.folderId)
            dismissLibraryDrag(moved ? plan.point : dragVisual.origin)
        } else if (plan?.slot >= 0) {
            const from = Qt.point(dragVisual.x, dragVisual.y)
            const current = projectRows.map(p => p.id)
            const picked = new Set(dragVisual.referenceItems.map(item => item.id))
            const insertion = current.slice(0, plan.slot).filter(pid => !picked.has(pid)).length
            const remaining = current.filter(pid => !picked.has(pid))
            remaining.splice(insertion, 0, ...current.filter(pid => picked.has(pid)))
            if (remaining.join(",") !== current.join(","))
                studio.perform("reorderProjects", {projectIds: remaining})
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
        signal picked(int modifiers)
        property bool didDrag: false
        hoverEnabled: true
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.ArrowCursor
        drag.target: canDrag ? pointer : null
        drag.smoothed: false
        drag.onActiveChanged: if (drag.active) {
            didDrag = true
            root.startLibraryDrag(handle)
        }
        onPressed: mouse => {
            pressX = mouse.x
            pressY = mouse.y
            pointer.x = mouse.x
            pointer.y = mouse.y
            didDrag = false
            picked(mouse.modifiers)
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
        property var referenceItems: []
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
    onProjectRowsChanged: {
        if (!selectionKeys.length) return
        const available = new Set(visibleKeys())
        const remaining = selectionKeys.filter(key => available.has(key))
        if (remaining.length !== selectionKeys.length) selectionKeys = remaining
        if (selectedId && !selectionKeys.includes("project/" + selectedId)) selectedId = ""
    }
    component Nav: ActionButton {
        required property string name
        property string panelName: ""
        objectName: "libraryNav-" + name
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
        onClicked: panelName ? root.host.showManager(panelName) : root.enter(name)
    }
    Panel {
        Layout.preferredWidth: Math.max(143, root.width * .128)
        Layout.fillHeight: true
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 5
            Nav {
                name: "全部项目"
                glyph: "grid"
            }
            Nav {
                name: "导出"
                glyph: "editExport"
            }
            Nav {
                name: "批量任务"
                glyph: "home6"
            }
            Nav {
                name: "用量统计"
                glyph: "homeList"
            }
            Item {
                Layout.fillHeight: true
            }
            Nav {
                name: "最近删除"
                glyph: "homeTrash"
            }
            Nav {
                name: "素材目录"
                glyph: "homeFolder"
                panelName: name
            }
            Nav {
                name: "剪辑风格"
                glyph: "editStack"
                panelName: name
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
                    onClicked: root.enterFolder("")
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
                    visible: root.trash
                    objectName: "clearTrash"
                    text: "清空最近删除"
                    enabled: root.catalog.projects.some(p => !!p.trashedAt)
                    onClicked: root.removeProjects(root.catalog.projects.filter(p => !!p.trashedAt).map(p => p.id))
                }
                ActionButton {
                    visible: root.showProjects && !root.trash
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
            Loader {
                active: root.viewingExports
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: Component { ExportsPage { host: root.host } }
            }
            BatchPage {
                host: root.host
                visible: root.managedArea
                Layout.fillHeight: true
                Layout.fillWidth: true
            }
            RowLayout {
                visible: root.showProjects && !root.trash && !root.folderId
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
                visible: root.showProjects && !root.trash && !root.folderId && count > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 66
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: root.catalog.folders
                delegate: Rectangle {
                    id: folderTile
                    required property var modelData
                    objectName: "libraryFolder-" + modelData.id
                    readonly property alias contextMenu: folderOptions
                    readonly property bool dropHighlighted: folderDrop.containsDrag
                    readonly property bool selected: root.selectedKeys.has("folder/" + modelData.id)
                    width: Math.min(230, Math.max(145, folderList.width * .32))
                    height: 60
                    opacity: dragVisual.visible &&
                             dragVisual.referenceItems.some(item => item.kind === "folder" && item.id === modelData.id) ? .44 : 1
                    color: dropHighlighted || selected ? Theme.selected
                        : folderMouse.pressed ? Theme.pressed : folderMouse.containsMouse ? Theme.hover : Theme.inset
                    radius: 8
                    border.color: dropHighlighted || activeFocus ? Theme.focus : Theme.line
                    border.width: dropHighlighted ? 2 : 1
                    activeFocusOnTab: true
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.selected: selected
                    Keys.onPressed: event => {
                        if (root.librarySelectionKey(event, "folder", modelData.id))
                            event.accepted = true
                        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            root.enterFolder(modelData.id)
                            event.accepted = true
                        }
                    }
                    Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 100 } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        anchors.rightMargin: 41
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
                                text: (root.catalog.folderCounts.get(folderTile.modelData.id) || 0)
                                      + " 个项目"
                                color: Theme.secondary
                                font.pixelSize: 10
                            }
                        }
                    }
                    LibraryDragHandle {
                        id: folderMouse
                        z: 1
                        anchors.fill: parent
                        referenceKind: "folder"
                        referenceId: folderTile.modelData.id
                        title: folderTile.modelData.name
                        onPicked: modifiers => {
                            root.chooseReference("folder", referenceId, modifiers, true)
                            folderTile.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        onClicked: mouse => {
                            if (!didDrag && !mouse.modifiers)
                                root.chooseReference("folder", referenceId, 0, false)
                        }
                        onDoubleClicked: mouse => { if (!mouse.modifiers) root.enterFolder(referenceId) }
                    }
                    ActionButton {
                        z: 2
                        anchors.right: parent.right
                        anchors.rightMargin: 7
                        anchors.verticalCenter: parent.verticalCenter
                        glyph: "homeRight"
                        plain: true
                        hint: "打开文件夹"
                        onClicked: root.enterFolder(folderTile.modelData.id)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: (point, button) => folderOptions.popup(folderTile, point.position.x, point.position.y)
                    }
                    AntMenu {
                        id: folderOptions
                        popupType: Popup.Item
                        AntMenuItem { text: "打开文件夹"; onTriggered: root.enterFolder(folderTile.modelData.id) }
                        AntMenuItem { text: "添加到对话"; onTriggered: studio.attachFolder(folderTile.modelData.id) }
                        AntMenuItem {
                            objectName: "deleteLibraryFolderAction"
                            text: "删除文件夹"
                            onTriggered: {
                                folderDeletion.targetFolder = folderTile.modelData
                                folderDeletion.open()
                            }
                        }
                    }
                    DropArea {
                        id: folderDrop
                        anchors.fill: parent
                        function accepts(event) {
                            return event.source === dragVisual && dragVisual.referenceItems.every(item => item.kind === "project")
                                && dragVisual.referenceItems.some(item =>
                                    root.catalog.byId.get(item.id)?.folderId !== folderTile.modelData.id)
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
                    text: root.selectionKeys.length > 1 ? "已选 " + root.selectionKeys.length + " 项" : projects.count + " 个项目"
                    color: Theme.secondary
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }
                ActionButton {
                    objectName: "projectViewToggle"
                    text: root.gridMode ? "列表" : "网格"
                    onClicked: root.gridMode = !root.gridMode
                }
                ActionButton {
                    visible: !root.trash
                    objectName: "projectDetailsButton"
                    text: "项目详情"
                    enabled: root.pickedIds.length === 1 && !!root.selectedId
                    onClicked: detailsDialog.open()
                }
                ActionButton {
                    id: sortButton
                    objectName: "librarySort"
                    text: root.sortMode === "name" ? "按名称排序" : root.sortMode === "opened" ? "按打开时间排序"
                        : root.sortMode === "manual" ? "自定义排序" : "按修改时间排序"
                    glyph: "homeList"
                    onClicked: projectSortMenu.popup(sortButton, 0, sortButton.height + 4)
                    AntMenu {
                        id: projectSortMenu
                        popupType: Popup.Item
                        ButtonGroup { id: librarySortChoices }
                        AntMenuItem {
                            text: "按打开时间排序"
                            checkable: true
                            ButtonGroup.group: librarySortChoices
                            checked: root.sortMode === "opened"
                            onTriggered: studio.perform("setProjectSort", {mode: "opened"})
                        }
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
                visible: root.showProjects && !root.gridMode
                Layout.leftMargin: Theme.libraryGutter
                Layout.rightMargin: Theme.libraryGutter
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
                        text: root.trash ? "删除时间" : "修改时间"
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
            Item {
                id: viewport
                visible: root.showProjects
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                GridView {
                id: projects
                objectName: "libraryProjectList"
                anchors.fill: parent
                anchors.leftMargin: Theme.libraryGutter
                anchors.rightMargin: Theme.libraryGutter
                readonly property int columns: root.gridMode ? Math.max(1, Math.floor(width / Theme.projectTileWidth)) : 1
                readonly property real rowHeight: Theme.projectRowHeight
                cellWidth: Math.max(1,Math.floor(width / columns))
                cellHeight: root.gridMode ? Theme.projectTileHeight : rowHeight + 4
                reuseItems: !dragVisual.dragging
                clip: true
                model: root.projectRows
                ScrollBar.vertical: ScrollBar {}
                DropArea {
                    id: projectDrop
                    parent: projects
                    anchors.fill: parent
                    property real pointerY: 0
                    property real pointerX: 0
                    onEntered: event => {
                        event.accepted = root.canReorder && event.source === dragVisual
                            && dragVisual.referenceItems.every(item => item.kind === "project")
                        if (!event.accepted) return
                        pointerX = event.x
                        pointerY = event.y
                        root.updateInsertSlot(pointerY,pointerX)
                    }
                    onPositionChanged: event => {
                        pointerX = event.x
                        pointerY = event.y
                        root.updateInsertSlot(pointerY,pointerX)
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
                            root.updateInsertSlot(projectDrop.pointerY, projectDrop.pointerX)
                        }
                    }
                }
                Rectangle {
                    id: insertMarker
                    objectName: "libraryInsertionMarker"
                    parent: projects
                    z: 2
                    visible: root.insertSlot >= 0 && dragVisual.dragging
                    x: root.gridMode ? Math.max(0,(root.insertSlot % projects.columns)*projects.cellWidth-2) : 0
                    y: projects.originY - projects.contentY + Math.floor(root.insertSlot / projects.columns) * projects.cellHeight
                    width: root.gridMode ? 2 : projects.width
                    height: root.gridMode ? projects.cellHeight : 2
                    radius: 1
                    color: Theme.focus
                    Accessible.ignored: true
                }
                LabelText {
                    anchors.centerIn: parent
                    visible: projects.count === 0
                    text: search.text ? "没有匹配的项目" : "暂无项目"
                    color: Theme.secondary
                }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "libraryProject-" + modelData.id
                    readonly property var editJob: root.projectJobStates[modelData.id] || ({})
                    readonly property string thumbnail: modelData.thumbnail || ""
                    readonly property bool selected: root.selectedKeys.has("project/" + modelData.id)
                    width: projects.cellWidth - (root.gridMode ? 8 : 0)
                    height: projects.cellHeight - (root.gridMode ? 8 : 4)
                    radius: 6
                    opacity: dragVisual.visible && dragVisual.referenceItems.some(item => item.kind === "project" && item.id === modelData.id) ? .44 : 1
                    color: rowMouse.pressed && !dragVisual.dragging ? Theme.pressed
                        : selected ? Theme.selected
                        : rowMouse.containsMouse ? Theme.hover : root.gridMode ? Theme.inset : "transparent"
                    activeFocusOnTab: true
                    border.color: activeFocus ? Theme.focus : "transparent"
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.selected: selected
                    Accessible.onPressAction: root.openOne(modelData.id)
                    Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 100 } }
                    Keys.onPressed: event => {
                        if (event.modifiers === Qt.AltModifier && (event.key === Qt.Key_Up || event.key === Qt.Key_Down))
                            event.accepted = root.reorderByStep(modelData.id, event.key === Qt.Key_Up ? -1 : 1)
                        else if (root.librarySelectionKey(event, "project", modelData.id))
                            event.accepted = true
                        else if (event.modifiers === Qt.NoModifier && !root.trash
                                 && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                            studio.openProjectFromLibrary(modelData.id)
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
                        canDrag: !root.trash
                        onPicked: modifiers => {
                            if (modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.ShiftModifier))
                                root.chooseReference("project", referenceId, modifiers, true)
                            row.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        onClicked: mouse => {
                            if (!didDrag && !mouse.modifiers) root.openOne(referenceId)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onPressed: mouse => {
                            root.showOptions(row.modelData.id, row, mouse.x, mouse.y)
                        }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.topMargin: root.gridMode ? Theme.projectTilePreview : 0
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 6
                        Rectangle {
                            visible: !root.gridMode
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
                                asynchronous: true
                                sourceSize: Qt.size(132, 93)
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
                        JobStatusLabel {
                            objectName: "libraryProjectStatus-" + row.modelData.id
                            job: row.editJob
                            text: job.status === "running" && job.filmVersion === 1
                                ? "AI 正在剪辑 " + Math.floor((job.progress || 0) * 100) + "%"
                                : JobState.label(job)
                            readonly property string detail: job.error || job.phase || ""
                            ToolTip.visible: statusHover.hovered && !!detail && detail !== text
                            ToolTip.text: detail
                            HoverHandler { id: statusHover }
                        }
                        LabelText {
                            visible: !root.gridMode
                            text: root.folderName(row.modelData.folderId)
                            Layout.preferredWidth: parent.width * .16
                            font.pixelSize: 11
                        }
                        LabelText {
                            visible: !root.gridMode
                            text: Qt.formatDateTime(new Date(root.trash ? row.modelData.trashedAt : row.modelData.updatedAt), "MM-dd hh:mm")
                            Layout.preferredWidth: parent.width * .15
                            font.pixelSize: 11
                        }
                        LabelText {
                            visible: !root.gridMode
                            text: root.host.formatTime(root.projectDuration(row.modelData))
                            Layout.preferredWidth: 42
                            font.pixelSize: 11
                        }
                        ActionButton {
                            id: projectOverflow
                            glyph: "homeMore"
                            plain: true
                            hint: "项目操作"
                            onClicked: {
                                root.showOptions(row.modelData.id,projectOverflow,0,projectOverflow.height)
                            }
                        }
                    }
                    Loader {
                        active: root.gridMode
                        width: parent.width
                        height: Theme.projectTilePreview
                        sourceComponent: Item {
                            ThemedIcon {
                                anchors.centerIn: parent
                                width: Theme.controlSm
                                height: width
                                source: "icons/editFilm.svg"
                            }
                            Image {
                                anchors.fill: parent
                                anchors.margins: 4
                                source: row.thumbnail
                                sourceSize: Qt.size(400,240)
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                                clip: true
                            }
                        }
                    }
                }
                }
                MouseArea {
                    id: rubber
                    anchors.fill: parent
                    preventStealing: true
                    property point origin
                    property var base: []
                    onPressed: mouse => {
                        const point = mapToItem(projects.contentItem,mouse.x,mouse.y)
                        if (projects.indexAt(point.x,point.y) >= 0 ||
                            (mouse.x >= projects.x + projects.width - 10 && mouse.x < projects.x + projects.width)) {
                            mouse.accepted = false
                            return
                        }
                        projects.forceActiveFocus()
                        base = mouse.modifiers & (Qt.ControlModifier | Qt.MetaModifier) ? root.selectionKeys.slice() : []
                        origin = point
                        if (!base.length) root.resetSelection()
                    }
                    function updateBox() {
                        if (!pressed) return
                        const point = mapToItem(projects.contentItem,mouseX,mouseY)
                        const x1 = Math.min(origin.x,point.x), x2 = Math.max(origin.x,point.x)
                        const y1 = Math.min(origin.y,point.y), y2 = Math.max(origin.y,point.y)
                        const start = projects.contentItem.mapToItem(rubber,x1,y1)
                        box.x = start.x
                        box.y = start.y
                        box.width = x2-x1
                        box.height = y2-y1
                        const keys = new Set(base)
                        const first = Math.max(0,Math.floor((y1-projects.originY)/projects.cellHeight)*projects.columns)
                        const end = Math.min(projects.count,(Math.floor((y2-projects.originY)/projects.cellHeight)+1)*projects.columns)
                        for (let i=first; i<end; ++i) {
                            const x = i%projects.columns*projects.cellWidth
                            const y = projects.originY + Math.floor(i/projects.columns)*projects.cellHeight
                            if (x2>x && x1<x+projects.cellWidth-(root.gridMode?8:0) &&
                                y2>y && y1<y+projects.cellHeight-(root.gridMode?8:4))
                                keys.add("project/"+root.projectRows[i].id)
                        }
                        root.selectionKeys = Array.from(keys)
                        root.selectionAnchor = root.selectionKeys[0] || ""
                        root.selectedId = root.selectionAnchor.slice(8)
                    }
                    onPositionChanged: updateBox()
                    Timer {
                        interval: 16
                        repeat: true
                        running: rubber.pressed && (rubber.mouseY<16 || rubber.mouseY>rubber.height-16)
                        onTriggered: {
                            projects.contentY = projects.originY + Math.max(0,Math.min(projects.contentHeight-projects.height,
                                projects.contentY-projects.originY+(rubber.mouseY<16?-8:8)))
                            rubber.updateBox()
                        }
                    }
                    Rectangle {
                        id: box
                        visible: rubber.pressed && width>0 && height>0
                        color: Qt.alpha(Theme.focus,0.12)
                        border.color: Theme.focus
                    }
                    onReleased: box.width = 0
                    onCanceled: box.width = 0
                }
            }
        }
    }
    AntMenu {
        id: restoreMenu
        onClosed: if (root.browsingProjects) projects.forceActiveFocus()
        implicitHeight: Theme.controlSm + topPadding + bottomPadding
        popupType: Popup.Item
        objectName: "libraryRestoreMenu"
        AntMenuItem {
            objectName: "restoreSelection"
            text: "恢复"
            onTriggered: studio.changeLibraryProjects("restoreProject",root.pickedIds)
        }
    }
    AntMenu {
        id: projectOptions
        onClosed: if (root.browsingProjects) projects.forceActiveFocus()
        implicitWidth: 148
        implicitHeight: count * Theme.controlSm + topPadding + bottomPadding
        popupType: Popup.Item
        objectName: "libraryProjectOptions-" + root.selectedId
        readonly property var selectedSet: new Set(root.pickedIds)
        readonly property bool allFavorite: root.pickedIds.every(id => root.catalog.byId.get(id)?.favorite)
        AntMenuItem {
            objectName: "openSelection"
            text: "打开项目"
            onTriggered: root.openGroup(root.pickedIds)
        }
        AntMenuItem {
            objectName: "attachSelection"
            text: "添加到对话"
            onTriggered: studio.attachLibraryItems(root.pickedIds.map(id => ({kind:"project",id})))
        }
        AntMenuItem {
            objectName: "favoriteSelection"
            text: projectOptions.allFavorite ? "取消收藏" : "收藏"
            onTriggered: studio.changeLibraryProjects(projectOptions.allFavorite ? "unfavorite" : "favorite",root.pickedIds)
        }
        AntMenuItem {
            enabled: projectOptions.visible && root.projectRows.some((p,i,rows) => i > 0 && projectOptions.selectedSet.has(p.id) && !projectOptions.selectedSet.has(rows[i-1].id))
            text: "上移"
            onTriggered: root.shiftGroup(-1)
        }
        AntMenuItem {
            enabled: projectOptions.visible && root.projectRows.some((p,i,rows) => i+1 < rows.length && projectOptions.selectedSet.has(p.id) && !projectOptions.selectedSet.has(rows[i+1].id))
            text: "下移"
            onTriggered: root.shiftGroup(1)
        }
        AntMenuItem {
            objectName: "trashSelection"
            text: "移到最近删除"
            onTriggered: root.removeProjects(root.pickedIds)
        }
    }
    AntDialog {
        id: permanent
        objectName: "confirmPurge"
        property var targets: []
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "永久删除 " + targets.length + " 个项目？"
        standardButtons: Dialog.Yes | Dialog.No
        LabelText { text: "无法恢复，源文件保留" }
        onAccepted: studio.changeLibraryProjects("purge",targets)
    }
    AntDialog {
        id: restoreOpen
        property string target: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "恢复并打开项目？"
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: if (studio.changeLibraryProjects("restoreProject",[target])) root.openGroup([target])
    }
    AntDialog {
        id: folderDeletion
        objectName: "deleteLibraryFolderDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 320
        property var targetFolder: ({})
        title: "删除「" + (targetFolder.name || "") + "」？"
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: studio.perform("deleteFolder", {folderId: targetFolder.id})
        contentItem: LabelText {
            text: "文件夹内的项目会移到「最近删除」。"
            wrapMode: Text.Wrap
        }
    }
    Chat {
        objectName: "projectLibraryChat"
        visible: root.showProjects || root.viewingExports
        Layout.preferredWidth: Math.max(298, Math.min(470, root.width * .32))
        Layout.fillHeight: true
        host: root.host
        projectChat: false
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
                    else studio.openProjectFromLibrary(root.selectedId)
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

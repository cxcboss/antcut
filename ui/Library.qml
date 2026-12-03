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
    property bool newest: true
    property bool trash: area === "最近删除"
    property var selected: studio.projects.find(p => p.id === selectedId) || ({})
    function folderName(id) {
        return (studio.folders.find(f => f.id === id) || {}).name || "本机草稿箱"
    }
    function projectDuration(p) {
        return p.durationMs ?? (p.clips || []).reduce((n, c) => Math.max(n, c.startMs + c.durationMs), 0)
    }
    function enter(name) {
        folderId = ""
        area = name
        selectedId = ""
        managed.current = {}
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
                    width: Math.min(230, Math.max(145, folderList.width * .32))
                    height: 60
                    color: folderMouse.pressed ? Theme.pressed : folderMouse.containsMouse ? Theme.hover : Theme.inset
                    radius: 8
                    border.color: Theme.line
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
                    Item {
                        id: folderDrag
                        property string referenceKind: "folder"
                        property string referenceId: folderTile.modelData.id
                        Drag.active: folderMouse.drag.active
                        Drag.source: folderDrag
                        Drag.hotSpot.x: 0
                        Drag.hotSpot.y: 0
                    }
                    MouseArea {
                        id: folderMouse
                        hoverEnabled: true
                        anchors.fill: parent
                        drag.target: folderDrag
                        onPressed: m => {
                            folderDrag.x = m.x
                            folderDrag.y = m.y
                        }
                        onReleased: folderDrag.Drag.drop()
                        onClicked: root.folderId = folderTile.modelData.id
                    }
                    DropArea {
                        anchors.fill: parent
                        onDropped: d => {
                            if (d.source && d.source.referenceKind === "project") {
                                studio.perform("moveProject", {
                                                   projectId: d.source.referenceId,
                                                   folderId: folderTile.modelData.id
                                               })
                                d.acceptProposedAction()
                            }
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
                    text: root.newest ? "按修改时间排序" : "按名称排序"
                    glyph: "homeList"
                    onClicked: root.newest = !root.newest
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
                visible: root.showProjects
                Layout.fillHeight: true
                Layout.fillWidth: true
                clip: true
                spacing: 3
                model: studio.projects.filter(p => ((!!p.trashedAt) === root.trash) && (!root.folderId || p.folderId
                                                                                        === root.folderId) && (
                           root.area !== "已收藏" || p.favorite) && p.name.toLowerCase().includes(search.text.toLowerCase(
                                                                                                   ))).sort((a, b)
                => root.area === "最近打开" ? String(b.openedAt || b.updatedAt).localeCompare(String(a.openedAt
                || a.updatedAt)) : root.newest ? String(b.updatedAt).localeCompare(String(a.updatedAt)) : a.name.localeCompare(
                                                     b.name))
                LabelText {
                    anchors.centerIn: parent
                    visible: projects.count === 0
                    text: search.text ? "没有匹配的项目" : root.area === "已收藏" ? "暂无收藏项目" : "暂无项目"
                    color: Theme.secondary
                }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    height: 52
                    radius: 6
                    color: rowMouse.pressed ? Theme.pressed : root.selectedId === modelData.id ? Theme.selected : rowMouse.containsMouse ? Theme.hover :
                                                                                                   "transparent"

                    Item {
                        id: dragItem
                        property string referenceKind: "project"
                        property string referenceId: row.modelData.id
                        Drag.active: rowMouse.drag.active
                        Drag.source: dragItem
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        drag.target: dragItem
                        onPressed: m => {
                            root.selectedId = row.modelData.id
                            dragItem.x = m.x
                            dragItem.y = m.y
                        }
                        onReleased: dragItem.Drag.drop()
                        onDoubleClicked: if (!root.trash)
                                             studio.openProject(row.modelData.id)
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
                                source: row.modelData.thumbnail || ((row.modelData.assets || []).find(a => a.thumbnail)
                                                                    || {}).thumbnail || ""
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

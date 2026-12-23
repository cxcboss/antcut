import QtQuick
import QtQuick.Controls.Basic
import "ConnectionGroups.js" as Groups

ActionButton {
    id: root
    required property var host
    property bool management: false
    property var normalRolePopupOwner: null
    readonly property string connectionId: management ? studio.managerConnectionId : studio.activeConnectionId
    readonly property var choices: management ? studio.managerModelChoices : studio.editorModelChoices
    readonly property var available: Groups.ordered(studio.connections.filter(c => ["api","codex","gemini","local"].includes(c.kind)))
    readonly property var selected: available.find(c => c.id === connectionId) || ({})
    readonly property string selectedModel: choice(selected)
    readonly property alias popup: providers
    readonly property int count: available.length
    function choice(c) {
        return c.singleVisionModel || c.kind === "local" ? c.model || "" : choices[c.id] ?? c.model ?? ""
    }
    function options(c) {
        const items = []
        if (c.singleVisionModel || c.kind === "local")
            return [{label: c.model || "本机模型", value: c.model || ""}]
        if (c.kind !== "api") items.push({label: "官方默认", value: ""})
        const saved = c.savedModels || []
        const known = [choice(c), c.model].concat(saved, c.visionModels || [],
            saved.length ? [] : (c.recentModels || []).concat(c.models || []))
        const seen = new Set()
        for (const raw of known) {
            const id = (raw || "").trim()
            if (!id || seen.has(id)) continue
            const visual = (c.visionModels || []).includes(id) || c.visionModel === id
            const video = studio.videoRoute(c.kind, c.endpoint || "", id)
            items.push({label: id + (video ? " · 视频理解" : visual ? " · 视觉" : ""), value: id})
            seen.add(id)
        }
        items.push({label: "管理模型…", manage: true})
        return items
    }
    objectName: "chatConnectionChoice"
    glyph: "editAssist"
    plain: true
    active: providers.visible
    Accessible.name: "选择 AI 模型"
    Accessible.description: hint
    hint: providers.visible ? "" : (selected.name || "选择 AI 模型") + " · " + (selectedModel || "官方默认")
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    onClicked: providers.showPicker()

    // Both panes belong to one popup. A nested modal Menu grabs the pointer
    // and can keep its parent from receiving hover changes.
    Popup {
        id: providers
        PopupEnter { target: providers }
        parent: Overlay.overlay
        popupType: Popup.Item
        modal: true
        focus: true
        dim: false
        z: Theme.transientMenuLayer
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        margins: 8
        padding: 0
        background: null
        property point anchor
        property string scope
        property var entries: []
        property int activeRow: -1
        property bool inModels: false
        readonly property var current: entries[activeRow] || null
        readonly property alias apiList: apis.list
        readonly property alias modelList: models.list
        readonly property bool flip: parent && anchor.x + apis.width + models.width > parent.width - margins
        readonly property real room: Math.max(0, Math.min(Theme.menuMaximumHeight, anchor.y - margins - 4))
        readonly property real offset: current ? Math.max(0, activeRow * Theme.controlSm - apiList.contentY) : 0
        readonly property real overhang: current ? Math.max(0, models.height + offset - apis.height) : 0
        width: apis.width + (current ? models.width : 0)
        height: Math.min(room, apis.height + overhang)
        x: Math.max(margins, Math.min(anchor.x - apis.x, (parent?.width || 0) - width - margins))
        y: anchor.y - height - 4

        function showPicker() {
            if (visible || !parent) return
            scope = studio.projectId
            anchor = root.mapToItem(parent, 0, 0)
            activeRow = -1
            inModels = false
            // One immutable catalog per opening, even as a job refreshes settings.
            entries = root.available.map(c => ({label:c.name || c.id, id:c.id, items:root.options(c)}))
                .concat([{label:"管理连接…", manage:true}])
            apiList.currentIndex = -1
            apiList.positionViewAtBeginning()
            open()
        }
        function showRow(index) {
            inModels = false
            apiList.currentIndex = index
            const next = entries[index]?.items ? index : -1
            if (activeRow === next) return
            activeRow = next
            modelList.currentIndex = -1
            modelList.positionViewAtBeginning()
        }
        function choose(row) {
            if (!current || !row) return
            const id = current.id
            close()
            if (row.manage) root.host.showModels(id)
            else studio.selectChatModel(id, row.value, root.management)
        }
        function enterRow(index) {
            showRow(index)
            if (current) {
                inModels = true
                modelList.currentIndex = 0
            } else if (entries[index]?.manage) {
                close()
                root.host.showManager("模型连接")
            }
        }
        onOpened: panes.forceActiveFocus()
        onClosed: {
            activeRow = -1
            entries = []
            if (root.visible) root.forceActiveFocus()
        }
        NormalRolePopupFence {
            enabled: !!popupScope && (popupScope.watchBatchChoice === true || studio.normalRoleUiEnabled === true)
            target: enabled ? providers : null
            popupScope: root.normalRolePopupOwner
        }
        Connections {
            target: root.Window.window
            function onWidthChanged() { if (providers.visible) providers.close() }
            function onHeightChanged() { if (providers.visible) providers.close() }
        }
        Connections {
            target: studio
            function onProjectChanged() {
                if (providers.visible && providers.scope !== studio.projectId) providers.close()
            }
        }
        Timer {
            running: providers.visible
            repeat: true
            interval: 80
            onTriggered: {
                const p = root.mapToItem(providers.parent, 0, 0)
                if (!root.visible || Math.abs(p.x - providers.anchor.x) > 1 || Math.abs(p.y - providers.anchor.y) > 1)
                    providers.close()
            }
        }

        component Pane: Rectangle {
            property alias list: view
            property alias rows: view.model
            property alias options: view.delegate
            height: Math.min(providers.room, view.count * Theme.controlSm + 8)
            radius: Theme.controlRadius + 2
            color: Theme.raised
            border.color: Theme.strongLine
            ListView {
                id: view
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height
                highlightMoveDuration: 0
                highlightResizeDuration: 0
                ScrollIndicator.vertical: ScrollIndicator {}
            }
        }
        contentItem: Item {
            id: panes
            Keys.onPressed: event => {
                const key = event.key
                const list = providers.inModels ? models.list : apis.list
                const index = list.currentIndex
                if (key === Qt.Key_Up || key === Qt.Key_Down) {
                    const n = key === Qt.Key_Up ? (index <= 0 ? list.count-1 : index-1) : (index+1) % list.count
                    if (providers.inModels) list.currentIndex = n
                    else providers.showRow(n)
                    list.positionViewAtIndex(n, ListView.Contain)
                } else if (key === Qt.Key_Escape || key === Qt.Key_Left) {
                    if (providers.current) {
                        providers.inModels = false
                        providers.activeRow = -1
                    } else providers.close()
                } else if (key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Space || key === Qt.Key_Right) {
                    if (!providers.inModels) providers.enterRow(Math.max(0,index))
                    else if (key !== Qt.Key_Right) providers.choose(providers.current.items[index])
                } else if (key !== Qt.Key_Tab && key !== Qt.Key_Backtab) return
                event.accepted = true
            }
            MouseArea { anchors.fill: parent; onClicked: providers.close() }
            Pane {
                id: apis
                width: Math.min(224, Math.max(0, ((providers.parent?.width || 0) - 16) * 0.46))
                x: providers.flip && providers.current ? models.width : 0
                anchors.bottom: parent.bottom
                rows: providers.entries
                options: AntMenuItem {
                    required property int index
                    required property var modelData
                    width: apis.list.width
                    text: modelData.label
                    focusPolicy: Qt.NoFocus
                    rightPadding: 30
                    checkable: !modelData.manage
                    checked: modelData.id === root.connectionId
                    highlighted: index === apis.list.currentIndex
                    arrow: ThemedIcon {
                        visible: !parent.modelData.manage
                        source: "icons/homeRight.svg"
                        width: 16; height: 16
                        x: parent.width - width - 8
                        anchors.verticalCenter: parent.verticalCenter
                        rotation: providers.flip ? 180 : 0
                        color: Theme.secondary
                    }
                    onHoveredChanged: if (hovered) providers.showRow(index)
                    onClicked: { checked = Qt.binding(() => modelData.id === root.connectionId); providers.enterRow(index) }
                }
            }
            Pane {
                id: models
                visible: !!providers.current
                width: Math.min(292, Math.max(0, (providers.parent?.width || 0) - apis.width - 16))
                x: providers.flip ? 0 : apis.width
                y: Math.min(Math.max(0, parent.height - height), apis.y + providers.offset)
                rows: providers.current?.items || []
                options: AntMenuItem {
                    required property int index
                    required property var modelData
                    width: models.list.width
                    text: modelData.label
                    focusPolicy: Qt.NoFocus
                    checkable: !modelData.manage
                    checked: checkable && providers.current?.id === root.connectionId && modelData.value === root.selectedModel
                    highlighted: providers.inModels && index === models.list.currentIndex
                    onHoveredChanged: if (hovered) { providers.inModels = true; models.list.currentIndex = index }
                    onClicked: providers.choose(modelData)
                }
            }
        }
    }
}

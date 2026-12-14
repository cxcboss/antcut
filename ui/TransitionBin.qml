import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: root
    property var normalRolePopupOwner: null
    required property var host
    required property Item dragProxy
    required property bool canEdit
    property string chosenCut: ""
    property string focusedCutId: ""
    onFocusedCutIdChanged: if (focusedCutId) chosenCut = focusedCutId
    readonly property bool multiple: studio.selectedClipIds.length > 1
    readonly property var availableCuts: studio.transitionCuts
    readonly property var cuts: multiple ? availableCuts.filter(c =>
        studio.selectedClipIds.includes(c.leftClipId) && studio.selectedClipIds.includes(c.rightClipId)) : availableCuts
    readonly property var selectedClips: (studio.project.clips || []).filter(c => studio.selectedClipIds.includes(c.id))
    readonly property bool canFade: selectedClips.length > 0 && (selectedClips.every(c => c.track === "video")
        || selectedClips.every(c => c.track === "audio" || c.track === "voice"))
    readonly property int cutIndex: {
        const chosen = cuts.findIndex(c => c.rightClipId === chosenCut)
        if (chosen >= 0) return chosen
        const selected = cuts.findIndex(c => c.rightClipId === studio.selectedClipId)
        if (selected >= 0) return selected
        const after = cuts.findIndex(c => c.leftClipId === studio.selectedClipId)
        if (after >= 0) return after
        let index = -1
        let distance = Infinity
        for (let i = 0; i < cuts.length; i++) {
            const candidate = Math.abs(cuts[i].atMs - media.positionMs)
            if (candidate < distance) { distance = candidate; index = i }
        }
        return index
    }
    readonly property var cut: cuts[cutIndex] || ({})
    property int durationOverride: 0
    spacing: 7

    function resetProjectView() {
        chosenCut = ""
        durationOverride = 0
        grid.positionViewAtBeginning()
    }

    function setTransition(id, duration) {
        if (!cut.rightClipId || !canEdit) return
        chosenCut = cut.rightClipId
        studio.perform("setTransition", {rightClipId: cut.rightClipId, transitionId: id, durationMs: duration})
        media.seek(Math.max(0, cut.atMs - Math.round(duration / 2)))
    }
    function clipFade(side) {
        if (!canFade || !canEdit) return
        const video = selectedClips[0].track === "video"
        const prefix = video ? "fade" : "audioFade"
        const opposite = side === "In" ? "Out" : "In"
        const edits = selectedClips.map(c => {
            const other = c[prefix + opposite + "Ms"] ?? c["fade" + opposite + "Ms"] ?? 0
            const fields = {clipId: c.id}
            fields[prefix + side + "Ms"] = Math.max(0, Math.min(350, c.durationMs - other))
            return fields
        })
        const command = video ? "setFade" : "setAudioFade"
        if (multiple) studio.perform("batchClipProperties", {command: command, edits: edits})
        else studio.perform(command, edits[0])
    }
    Component.onCompleted: chosenCut = ""

    RowLayout {
        Layout.fillWidth: true
        AntComboBox {
            normalRolePopupOwner: root.normalRolePopupOwner
            id: cutsCombo
            objectName: "transitionCutPicker"
            Layout.fillWidth: true
            implicitHeight: Theme.controlSm
            enabled: root.cuts.length > 0
            textRole: "label"
            model: root.cuts.map(c => ({label: "切点 " + root.host.formatTimecode(c.atMs)}))
            currentIndex: root.cutIndex
            displayText: currentIndex < 0 ? "暂无相邻切点" : currentText
            onActivated: index => {
                root.chosenCut = root.cuts[index].rightClipId
                root.durationOverride = 0
                media.seek(root.cuts[index].atMs)
            }
        }
        ActionButton {
            visible: !!root.cut.transitionId
            text: "移除"
            plain: true
            implicitHeight: Theme.controlSm
            enabled: root.canEdit
            onClicked: studio.perform("setTransition", {rightClipId: root.cut.rightClipId, transitionId: "none"})
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !!root.cut.rightClipId
        LabelText { text: "时长"; color: Theme.secondary; font.pixelSize: 11 }
        AntComboBox {
            normalRolePopupOwner: root.normalRolePopupOwner
            implicitWidth: 103
            implicitHeight: Theme.controlSm
            model: [{label: "随转场", ms: 0}, {label: "0.2 秒", ms: 200}, {label: "0.35 秒", ms: 350},
                    {label: "0.5 秒", ms: 500}, {label: "0.8 秒", ms: 800}]
            textRole: "label"
            onActivated: index => {
                root.durationOverride = model[index].ms
                if (root.cut.transitionId) {
                    const preset = studio.transitions.find(item => item.id === root.cut.transitionId)
                    root.setTransition(root.cut.transitionId, root.durationOverride || preset.durationMs)
                }
            }
        }
        Item { Layout.fillWidth: true }
        LabelText {
            visible: !!root.cut.name
            text: (root.cut.name || "") + " · " + (Number(root.cut.durationMs || 0) / 1000).toFixed(2) + " 秒"
            color: Theme.secondary
            font.pixelSize: 11
        }
    }
    LabelText {
        Layout.fillWidth: true
        visible: root.cuts.length === 0
        text: root.multiple ? "请选择切点两侧相邻的主轨片段" : "两个主轨镜头贴在一起后即可添加转场"
        wrapMode: Text.Wrap
        color: Theme.secondary
        font.pixelSize: 11
    }
    GridView {
        id: grid
        objectName: "transitionLibrary"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 86
        clip: true
        model: studio.transitions
        cellWidth: Math.floor(width / (width >= 255 ? 3 : 2))
        cellHeight: 66
        ScrollBar.vertical: ScrollBar {}
        delegate: AbstractButton {
            id: tile
            required property var modelData
            width: grid.cellWidth - 5
            height: grid.cellHeight - 5
            objectName: "transitionPreset-" + modelData.id
            enabled: root.canEdit && root.availableCuts.length > 0
            hoverEnabled: true
            Accessible.name: modelData.name
            ToolTip.visible: hovered && !pointer.pressed
            ToolTip.text: modelData.scene + "。拖到主轨切点可添加或替换转场。"
            property real phase: 0.35
            NumberAnimation on phase {
                running: tile.hovered && !Theme.reduceMotion
                from: 0
                to: 1
                loops: Animation.Infinite
                duration: 1000
            }
            background: Rectangle {
                radius: Theme.controlRadius
                color: root.cut.transitionId === tile.modelData.id ? Theme.selected : tile.hovered ? Theme.hover : "transparent"
                border.color: tile.visualFocus ? Theme.focus : "transparent"
            }
            contentItem: ColumnLayout {
                spacing: 3
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    Layout.margins: 3
                    color: tile.phase < .5 ? "#2d526e" : "#259279"
                    radius: 4
                    clip: true
                    Rectangle {
                        id: previewShape
                        readonly property real energy: Math.max(0, 1 - Math.abs(tile.phase - .5) * 4)
                        anchors.centerIn: parent
                        width: parent.width * .33
                        height: parent.height * .58
                        radius: height / 3
                        color: tile.phase < .5 ? "#70bbee" : "#9ae0c4"
                        scale: tile.modelData.id.indexOf("zoom") === 0 ? 1 + .4 * energy : 1
                        transform: Translate {
                            x: tile.modelData.id === "whip-left" ? -previewShape.energy * 16 : tile.modelData.id === "whip-right" ? previewShape.energy * 16 : 0
                            y: tile.modelData.id === "whip-up" ? -previewShape.energy * 10 : tile.modelData.id === "whip-down" ? previewShape.energy * 10 : 0
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: tile.modelData.id === "white-flash" ? "white" : tile.modelData.id === "black-dip" ? "black" : "#467da8"
                        opacity: ["white-flash", "black-dip", "dissolve"].includes(tile.modelData.id)
                                 ? Math.max(0, 1 - Math.abs(tile.phase - .5) * 5) : 0
                    }
                }
                LabelText {
                    Layout.fillWidth: true
                    text: tile.modelData.name
                    font.pixelSize: 11
                    horizontalAlignment: Text.AlignHCenter
                }
            }
            onClicked: root.setTransition(modelData.id, root.durationOverride || modelData.durationMs)
            MouseArea {
                id: pointer
                anchors.fill: parent
                preventStealing: true
                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                drag.target: root.dragProxy
                drag.smoothed: false
                property bool dragged: false
                function moveProxy(x, y) {
                    const p = mapToItem(root.dragProxy.parent, x, y)
                    root.dragProxy.x = p.x
                    root.dragProxy.y = p.y
                }
                onPressed: mouse => {
                    dragged = false
                    root.dragProxy.draggedAssetId = ""
                    root.dragProxy.draggedStickerId = ""
                    root.dragProxy.draggedTransitionId = tile.modelData.id
                    root.dragProxy.transitionDuration = root.durationOverride || tile.modelData.durationMs
                    root.dragProxy.assetName = tile.modelData.name
                    moveProxy(mouse.x, mouse.y)
                }
                drag.onActiveChanged: if (drag.active) {
                    dragged = true
                    root.dragProxy.Drag.start(Qt.CopyAction)
                }
                onReleased: mouse => {
                    if (root.dragProxy.Drag.active) {
                        moveProxy(mouse.x, mouse.y)
                        root.dragProxy.Drag.drop()
                    }
                }
                onCanceled: if (root.dragProxy.Drag.active) root.dragProxy.Drag.cancel()
                onClicked: {
                    if (dragged) return
                    tile.forceActiveFocus(Qt.MouseFocusReason)
                    tile.clicked()
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.canFade
        ActionButton { text: "片段淡入"; plain: true; implicitHeight: Theme.controlSm; enabled: root.canEdit; onClicked: root.clipFade("In") }
        ActionButton { text: "片段淡出"; plain: true; implicitHeight: Theme.controlSm; enabled: root.canEdit; onClicked: root.clipFade("Out") }
    }
}

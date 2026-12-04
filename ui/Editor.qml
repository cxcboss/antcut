import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0
import QtCore

Item {
    id: root
    objectName: "editingWorkspace"
    required property var host
    property var activeJob: studio.jobs.find(j => j.projectId === studio.project.id && j.status === "running") || ({})
    readonly property bool interactionLocked: shield.blocksInput
    property var snapshots: ({})
    property string observedProject: ""
    property string highlightedAsset: ""
    readonly property bool transitionBin: studio.panel === "转场"
    readonly property bool canShowEdit: visible && host.editing && !host.editorObscured && !playerFocused && !douyinPreview.visible &&
                                         !canvasDialog.visible && !trim.visible
    readonly property var readingSources: new Map()
    function insertSticker(templateId, at, placement) {
        if (interactionLocked || studio.busy) return
        const count = (studio.project.clips || []).length
        studio.perform("addSticker", Object.assign(placement || ({}), {stickerId: templateId, startMs: at}))
        const clips = studio.project.clips || []
        if (clips.length === count + 1) {
            studio.selectedClipId = clips[clips.length - 1].id
            media.seek(at)
        }
    }
    function keepFocusOnChat() {
        if (!interactionLocked) return
        for (let item = host.activeFocusItem; item; item = item.parent) {
            if (item === workArea || item === focusPane) {
                assistantPane.focusDraft()
                return
            }
        }
    }
    onInteractionLockedChanged: {
        if (interactionLocked && playerFocused) togglePlayerFocus()
        if (interactionLocked && assetDrag.Drag.active) assetDrag.Drag.cancel()
        keepFocusOnChat()
    }
    Connections {
        target: root.host
        function onActiveFocusItemChanged() { root.keepFocusOnChat() }
    }
    function clearEditResult() {
        voiceFlight.stop()
        captionFlight.stop()
        propertyFlight.stop()
        structureFlight.stop()
        timeline.clearResult()
    }
    onCanShowEditChanged: if (!canShowEdit && timeline) clearEditResult()
    function clipById(id) {
        const clip = (studio.project.clips || []).find(c => c.id === id)
        // Qt exposes nested QVariantMap values as live references. Keep this commit's scalar values.
        return clip && Object.assign({}, clip)
    }
    function sameWrite(projectId, expected) {
        if (!canShowEdit || studio.project.id !== projectId) return false
        const clip = clipById(expected.id)
        return !!clip && clip.assetId === expected.assetId && clip.text === expected.text &&
               clip.startMs === expected.startMs
    }
    function showNotice(text, at, stillApplies) {
        timeline.showResult(text + " · " + host.formatTimecode(at), stillApplies)
    }
    function deliver(flight, source, clip, label, replaced, after) {
        const pid = studio.project.id
        const block = timeline.clipItem(clip.id)
        const onScreen = !!flight.bounds(block)
        flight.expected = clip
        flight.projectId = pid
        flight.startFrom(onScreen ? source : null, onScreen ? block : timeline.trackHeading(clip.track),
                         label, clip.track === "voice" ? "editWave" : "editCc", function () {
            if (!root.sameWrite(pid, clip)) return
            if (replaced && block && onScreen) block.markReplacement()
            if (after) after()
        })
    }
    function showCommittedEdit(pid, operation, sourceId, assistant, results) {
        if (!canShowEdit || studio.project.id !== pid || !results.length) return
        const first = results[0]
        if (first.fields) {
            const clip = clipById(first.id)
            if (clip) {
                if (assistant) timeline.selection = clip.id
                propertyFlight.present(pid, operation, clip, first.fields, assistant, assistantPane.resultAnchor)
            }
            return
        }
        if (operation === "move" || operation === "remove") {
            const track = timeline.trackKinds.find(row => row[0] === first.track)
            const deleted = operation === "remove"
            const label = (track ? track[1] : "") + "片段已" + (deleted ? "移除" : "移动")
            if (assistant) timeline.revealEdit(first.track, first.startMs, deleted ? "remove" : "move", first.durationMs)
            const message = assistant && !deleted
                ? label + " · " + host.formatTimecode(first.beforeMs) + " → " + host.formatTimecode(first.startMs) : label
            showNotice(message, first.startMs, () => studio.project.id === pid &&
                       (deleted ? !clipById(first.id) : clipById(first.id)?.startMs === first.startMs))
            return
        }
        if (assistant && ["split", "splitAll", "trim", "trimLeft", "trimRight", "addClip", "importAssets"].includes(operation)) {
            const addition = operation === "addClip" || operation === "importAssets"
            const at = operation === "trimRight" || operation === "trim" ? first.startMs + first.durationMs : first.startMs
            const title = addition ? "添加片段" : operation.startsWith("split") ? "分割片段" : "裁剪片段"
            for (const clip of operation === "splitAll" ? results : [first])
                timeline.revealEdit(clip.track, at, addition ? "add" : "cut", clip.durationMs)
            showNotice(title + (results.length > 1 ? " · " + results.length + " 段" : ""), at)
            if (addition)
                structureFlight.startFrom(assistantPane.resultAnchor, timeline.clipItem(first.id) ||
                    timeline.trackHeading(first.track), title, "editPlus")
            return
        }
        let source = assistantPane.resultAnchor
        if (!assistant) {
            if (!readingSources.has(sourceId)) return
            source = inspector.clipId === sourceId ? readingSources.get(sourceId) : null
            readingSources.delete(sourceId)
        }
        const sound = results.find(c => c.track === "voice"), text = results.find(c => c.track === "subtitle")
        const voice = sound && clipById(sound.id), caption = text && clipById(text.id)
        if (!voice && !caption) return
        const label = voice ? (sound.replacement ? "配音已替换" : "配音已写入") : (text.replacement ? "字幕已更新" : "字幕已写入")
        showNotice(label + (voice && caption ? "，字幕已同步" : ""), (voice || caption).startMs,
                   () => (!voice || sameWrite(pid, voice)) && (!caption || sameWrite(pid, caption)))
        const showCaption = () => {
            if (caption && sameWrite(pid, caption))
                deliver(captionFlight, voice ? timeline.clipItem(voice.id) : source, caption,
                        voice ? "同步字幕" : text.replacement ? "更新字幕" : "添加字幕", false)
        }
        if (voice)
            deliver(voiceFlight, source, voice, sound.replacement ? "替换配音" : "生成配音", sound.replacement, showCaption)
        else
            showCaption()
    }
    function followEdits() {
        let pid = studio.project.id || "", previous = observedProject === pid ? snapshots : {}, next = {}, changed = null

        for (let c of (studio.project.clips || [])) {
            let signature = JSON.stringify(c)
            next[c.id] = signature
            if (previous[c.id] !== signature)
                changed = c
        }
        if (observedProject === pid && studio.busy && changed) {
            timeline.selection = changed.id
            highlightedAsset = changed.assetId || ""
            media.seek(changed.startMs)
        }
        snapshots = next
        observedProject = pid
    }
    Component.onCompleted: {
        followEdits()
        initialLayout.start()
    }
    Timer {
        id: initialLayout
        interval: 0
        onTriggered: root.selectLayout("default")
    }
    Connections {
        target: studio
        function onProjectChanged() {
            if (root.observedProject !== (studio.project.id || "")) {
                root.readingSources.clear()
                root.clearEditResult()
            } else {
                for (const f of [voiceFlight, captionFlight])
                    if (f.destination && !root.sameWrite(f.projectId, f.expected)) f.stop()
                if (propertyFlight.destination && !propertyFlight.stillApplies()) propertyFlight.stop()
            }
            root.followEdits()
        }
        function onTimelineEditCommitted(projectId, operation, sourceClipId, assistant, clips) {
            root.showCommittedEdit(projectId, operation, sourceClipId, assistant, clips)
        }
        function onClipSpeechChanged() {
            for (const id of root.readingSources.keys())
                if (!studio.speakingClipIds.includes(id)) root.readingSources.delete(id)
        }
    }
    onActiveJobChanged: if (activeJob.activeClipId) {
        timeline.selection = activeJob.activeClipId
    }
    function addSubtitle(source = binAction) {
        if (studio.busy) return
        const at = media.positionMs
        if (media.playing) media.playPause()
        if (studio.addCaption("默认字幕", at)) {
            const pid = studio.project.id, clip = clipById(studio.selectedClipId)
            if (canShowEdit && clip) {
                deliver(captionFlight, source, clip, "添加字幕", false)
                showNotice("字幕已写入", clip.startMs, () => sameWrite(pid, clip))
            }
            inspector.tab = "文本"
            if (clip) Qt.callLater(() => {
                if (inspector.clipId === clip.id && inspector.activeTab === "文本") inspector.focusCaption()
            })
        }
    }
    function editCanvas() {
        frameWidth.text = String(studio.project.width)
        frameHeight.text = String(studio.project.height)
        frameRate.text = String(studio.project.fps)
        automaticFrameRate.checked = studio.project.fpsAutomatic ?? !studio.project.formatManual
        canvasDialog.open()
    }
    property alias timelineView: timeline
    property alias inspectorTab: inspector.tab
    property bool playerFocused: false
    property int previousVisibility: Window.Windowed
    property Item previousFocusItem
    function togglePlayerFocus() {
        if (playerFocused) {
            playerFocused = false
            host.visibility = previousVisibility
            if (previousFocusItem?.visible && previousFocusItem.enabled)
                previousFocusItem.forceActiveFocus()
            previousFocusItem = null
            return
        }
        previousVisibility = host.visibility
        previousFocusItem = host.activeFocusItem
        media.clearHoverPreview()
        playerFocused = true
        host.showFullScreen()
        focusPane.forceActiveFocus()
    }
    FullscreenPreview {
        id: focusPane
        objectName: "fullscreenPreview"
        parent: root.host.contentItem
        anchors.fill: parent
        z: 20
        visible: root.playerFocused
        onCloseRequested: root.togglePlayerFocus()
    }
    DouyinPreview {
        id: douyinPreview
        videoAspect: (studio.project.width || 16) / (studio.project.height || 9)
    }
    readonly property var layoutOptions: [
        {id:"default", name:"默认布局"}, {id:"audio", name:"音频创作"},
        {id:"portraitRight", name:"竖屏创作（右）"}, {id:"portraitLeft", name:"竖屏创作（左）"},
        {id:"inspector", name:"属性调节优先"}, {id:"media", name:"媒体素材优先"}
    ]
    property string workspaceLayout: "default"
    property bool layoutReady: false
    readonly property bool portrait: workspaceLayout === "portraitLeft" || workspaceLayout === "portraitRight"

    Settings {
        id: layoutSettings
        location: root.host.fileUrl(studio.dataPath + "/workspace-layout.ini")
        category: "Workspace"
    }
    function rememberLayout() {
        if (!layoutReady)
            return
        for (const view of [outer, docks, rows, top]) {
            layoutSettings.setValue(workspaceLayout + "/" + view.objectName, view.saveState())
        }
        layoutSettings.sync()
    }
    function selectLayout(key, reset = false) {
        if (!layoutOptions.some(l => l.id === key))
            key = "default"
        if (layoutReady && key === workspaceLayout && !reset)
            return
        layoutReady = false
        workspaceLayout = key
        layoutSettings.setValue("selected", key)
        if (reset) {
            for (const view of [outer, docks, rows, top])
                layoutSettings.setValue(key + "/" + view.objectName, "")
        }
        const views = [outer, docks, rows, top], stored = {}
        for (const view of views)
            stored[view.objectName] = layoutSettings.value(key + "/" + view.objectName, "")
        // A restored pixel size must survive the asynchronous sizing of a newly loaded editor.
        const initial = (view, size) => stored[view.objectName] ? size() : Qt.binding(size)
        assistantDock.SplitView.preferredWidth = initial(outer, () => Math.max(178, outer.width * .18))
        leftDock.SplitView.preferredWidth = initial(docks, () => docks.width * (workspaceLayout === "media" ? .37 : .32))
        rightDock.SplitView.preferredWidth = initial(docks, () => docks.width * (workspaceLayout === "inspector" ? .37 : .32))
        timelineDock.SplitView.preferredHeight = initial(rows, () => rows.height * (workspaceLayout === "audio" ? .48 : .31))
        materialDock.SplitView.preferredWidth = initial(top, () => top.width * (portrait ? .48 : workspaceLayout === "inspector" ? .43 : .29))
        inspectorDock.SplitView.preferredWidth = initial(top, () => top.width * (workspaceLayout === "media" ? .42 : .29))
        for (const view of views) {
            const state = stored[view.objectName]
            if (state)
                view.restoreState(state)
        }
        layoutSettings.sync()
        layoutReady = true
    }
    function timecode(ms) {
        return root.host.formatTimecode(ms)
    }
    component Divider: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        color: SplitHandle.pressed ? Theme.focus : SplitHandle.hovered ? Theme.strongLine : "transparent"
    }
    SplitView {
        id: outer
        objectName: "assistantSplit"
        anchors.fill: parent
        handle: Divider {}
        onResizingChanged: if (!resizing) root.rememberLayout()
        Item {
            id: assistantDock
            SplitView.minimumWidth: Math.min(178, outer.width * .20)
            SplitView.maximumWidth: outer.width * .40
            Chat { id: assistantPane; anchors.fill: parent; host: root.host }
        }
        Item {
            id: workArea
            SplitView.fillWidth: true
            SplitView.minimumWidth: Math.min(590, outer.width * .70)
            HoverHandler {
                onHoveredChanged: {
                    if (!hovered || root.interactionLocked) return
                    for (let item = root.host.activeFocusItem; item; item = item.parent) {
                        if (item !== assistantDock) continue
                        workArea.forceActiveFocus(Qt.MouseFocusReason)
                        break
                    }
                }
            }
            SplitView {
                id: docks
                objectName: "workspaceSplit"
                anchors.fill: parent
                handle: Divider {}
                onResizingChanged: if (!resizing) root.rememberLayout()
                Item {
                    id: leftDock
                    visible: root.workspaceLayout === "portraitLeft" || root.workspaceLayout === "media"
                    SplitView.minimumWidth: Math.min(168, docks.width * .26)
                }
                SplitView {
                    id: rows
                    objectName: "timelineSplit"
                    orientation: Qt.Vertical
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: Math.min(410, docks.width * .58)
                    handle: Divider {}
                    onResizingChanged: if (!resizing) root.rememberLayout()
                    SplitView {
                        id: top
                        objectName: "upperSplit"
                        SplitView.fillHeight: true
                        SplitView.minimumHeight: 166
                        handle: Divider {}
                        onResizingChanged: if (!resizing) root.rememberLayout()
                        Item {
                            id: materialDock
                            visible: root.workspaceLayout !== "media"
                            SplitView.minimumWidth: 165
                        }
                        Item {
                            id: playerDock
                            visible: !root.portrait
                            SplitView.fillWidth: true
                            SplitView.minimumWidth: 154
                        }
                        Item {
                            id: inspectorDock
                            visible: root.workspaceLayout !== "inspector"
                            SplitView.fillWidth: root.portrait
                            SplitView.minimumWidth: 208
                        }
                    }
                    Item {
                        id: timelineDock
                        SplitView.minimumHeight: 142
                    }
                }
                Item {
                    id: rightDock
                    visible: root.workspaceLayout === "portraitRight" || root.workspaceLayout === "inspector"
                    SplitView.minimumWidth: Math.min(208, docks.width * .29)
                }
            }
        }
    }
    ResultFlight { id: importFlight }
    Item {
        id: assetDrag
        property string draggedAssetId: ""
        property string draggedAssetTrack: ""
        property string draggedStickerId: ""
        property string assetName: ""
        z: 20
        Drag.supportedActions: Qt.CopyAction
        Drag.proposedAction: Qt.CopyAction
        Drag.hotSpot: Qt.point(0, 0)
        Rectangle {
            visible: assetDrag.Drag.active
            x: 12
            y: 12
            width: Math.min(220, draggedName.implicitWidth + (stickerIcon.visible ? 48 : 20))
            height: stickerIcon.visible ? 34 : 28
            radius: Theme.controlRadius
            color: Theme.raised
            border.color: Theme.focus
            StickerArt {
                id: stickerIcon
                visible: assetDrag.draggedStickerId !== ""
                width: 30
                height: parent.height
                sticker: ({stickerId: assetDrag.draggedStickerId})
            }
            LabelText {
                id: draggedName
                anchors.fill: parent
                anchors.leftMargin: stickerIcon.visible ? 32 : 10
                anchors.rightMargin: 10
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: assetDrag.assetName
            }
        }
    }
    Connections {
        target: studio
        function onAssetsArrived(projectId, assetId, count) {
            Qt.callLater(() => {
                if (projectId !== studio.project.id || !bin.visible) return
                const index = bin.model.findIndex(a => a.id === assetId)
                if (index >= 0) importFlight.startFrom(binAction, bin.itemAtIndex(index),
                    count > 1 ? count + " 项素材" : bin.model[index].name, "editFilm")
            })
        }
    }
    Panel {
        objectName: "mediaBinPane"
        parent: root.workspaceLayout === "media" ? leftDock : materialDock
        anchors.fill: parent
        ColumnLayout {
            id: toolContent
            Connections {
                target: studio
                function onPanelChanged() {
                    if (studio.busy && !Theme.reduceMotion)
                        panelFade.restart()
                }
            }
            NumberAnimation {
                id: panelFade
                target: toolContent
                property: "opacity"
                from: 0.72
                to: 1
                duration: 145
                easing.type: Easing.OutQuad
            }
            anchors.fill: parent
            anchors.margins: 9
            spacing: 7
            RowLayout {
                Layout.fillWidth: true
                spacing: 2
                Repeater {
                    model: [["素材", "editFilm"], ["音频", "editNote"], ["字幕", "editCc"], ["贴纸", "editAssist"], ["转场", "editTrans"]]
                    AbstractButton {
                        id: toolTab
                        objectName: "binTab-" + text
                        required property var modelData
                        text: modelData[0]
                        Accessible.name: text
                        Layout.fillWidth: true
                        Layout.preferredWidth: 36
                        implicitHeight: 36
                        hoverEnabled: true
                        background: Rectangle {
                            color: toolTab.hovered ? Theme.hover : "transparent"
                            radius: 4
                            Rectangle {
                                visible: studio.panel === toolTab.text
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 20
                                height: 2
                                radius: 1
                                color: Theme.primary
                            }
                        }
                        contentItem: Column {
                            spacing: 1
                            ThemedIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 15
                                height: 15
                                source: "icons/" + toolTab.modelData[1] + ".svg"
                                color: studio.panel === toolTab.text ? Theme.text : Theme.secondary
                            }
                            LabelText {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: toolTab.text
                                font.pixelSize: 11
                            }
                        }
                        onClicked: {
                            studio.panel = text
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: Theme.line
            }
            StickerBin {
                objectName: "stickerLibrary"
                visible: studio.panel === "贴纸"
                enabled: !root.interactionLocked && !studio.busy
                Layout.fillWidth: true
                Layout.fillHeight: true
                dragProxy: assetDrag
                onInsert: templateId => root.insertSticker(templateId, media.positionMs)
            }
            ColumnLayout {
                visible: root.transitionBin
                Layout.fillWidth: true
                Layout.fillHeight: true
                Repeater {
                    model: [["淡入", "In"], ["淡出", "Out"]]
                    ActionButton {
                        required property var modelData
                        text: modelData[0]
                        enabled: ["video", "audio", "voice"].includes(timeline.selected.track) && !studio.busy
                        onClicked: {
                            const clip = timeline.selected
                            const audio = clip.track !== "video"
                            const prefix = audio ? "audioFade" : "fade"
                            const other = prefix + (modelData[1] === "In" ? "Out" : "In") + "Ms"
                            const current = prefix + modelData[1] + "Ms"
                            const args = {clipId: clip.id}
                            args[current] = Math.max(0, Math.min(350, clip.durationMs - (clip[other] || 0)))
                            studio.perform(audio ? "setAudioFade" : "setFade", args)
                            inspector.tab = "转场"
                        }
                    }
                }
                Item { Layout.fillHeight: true }
            }
            RowLayout {
                visible: !root.transitionBin && studio.panel !== "贴纸"
                Layout.fillWidth: true
                ActionButton {
                    id: binAction
                    objectName: studio.panel === "字幕" ? "insertCaption" : "importAssets"
                    text: studio.panel === "字幕" ? "添加字幕" : "导入"
                    enabled: !studio.busy
                    hint: studio.panel === "字幕" ? "在播放头处添加字幕" : ""
                    glyph: "editPlus1"
                    onClicked: studio.panel === "字幕" ? root.addSubtitle() : root.host.pick(false)
                }
                AntField {
                    id: term
                    glyph: "homeSearch"
                    Layout.fillWidth: true
                    implicitHeight: 30
                    placeholderText: "搜索" + (studio.panel || "素材")
                    selectByMouse: true
                }
            }
            LabelText {
                visible: !root.transitionBin && studio.panel !== "贴纸"
                text: studio.panel === "字幕" ? "时间线字幕" : studio.panel === "音频" ? "音频素材" : "全部素材  ·  " + studio.assets.length
                font.pixelSize: 11
                color: Theme.secondary
            }
            ImportFeedback {
                visible: studio.panel !== "贴纸"
                Layout.fillWidth: true
                projectId: studio.project.id || ""
                onLocate: assetId => {
                    studio.panel = "素材"
                    term.clear()
                    Qt.callLater(() => {
                        const index = bin.model.findIndex(a => a.id === assetId)
                        if (index < 0) return
                        bin.positionViewAtIndex(index, GridView.Contain)
                        Qt.callLater(() => importFlight.startFrom(null, bin.itemAtIndex(index), "", ""))
                    })
                }
            }
            GridView {
                id: bin
                objectName: "assetBin"
                visible: !root.transitionBin && !["字幕", "贴纸"].includes(studio.panel)
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                cellWidth: Math.max(90, width / 2)
                cellHeight: 105
                model: studio.assets.filter(a => (studio.panel !== "音频" || ["audio", "voice"].includes(a.kind)) && a.name.toLowerCase().includes(term.text.toLowerCase()))
                delegate: Item {
                    required property var modelData
                    id: tile
                    objectName: "assetTile-" + modelData.id
                    readonly property int encoded: modelData.proxyState === "encoding" && studio.proxyEncoding.source === modelData.path ? studio.proxyEncoding.percent : -1
                    readonly property string proxyLabel: encoded >= 0 ? "代理生成 " + encoded + "%" : ({"queued":"代理排队中", "encoding":"代理生成中", "ready":"代理就绪", "failed":"代理失败"})[modelData.proxyState] || ""
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    width: bin.cellWidth - 6
                    height: 102
                    Rectangle {
                        width: parent.width
                        height: 63
                        radius: 5
                        border.width: root.highlightedAsset === modelData.id && studio.busy ? 2 : 0
                        border.color: Theme.focus
                        color: Theme.inset
                        clip: true
                        ThemedIcon {
                            color: Theme.muted
                            anchors.centerIn: parent
                            width: 22
                            height: 22
                            visible: !(modelData.waveform || []).length
                            source: modelData.kind === "audio" ? "icons/editWave.svg" : "icons/editFilm.svg"
                        }
                        Image {
                            anchors.fill: parent
                            source: modelData.thumbnail || ""
                            fillMode: Image.PreserveAspectCrop
                        }
                        Waveform {
                            anchors.fill: parent
                            anchors.margins: 6
                            peaks: modelData.kind === "audio" ? (modelData.waveform || []) : []
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.right: parent.right
                            anchors.margins: 4
                            width: duration.implicitWidth + 8
                            height: 16
                            color: Theme.primary
                            radius: 3
                            LabelText {
                                id: duration
                                anchors.centerIn: parent
                                text: root.host.formatTime(modelData.durationMs)
                                color: Theme.inverseText
                                font.pixelSize: 10
                            }
                        }
                    }
                    LabelText {
                        y: 67
                        width: parent.width
                        text: modelData.name
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    LabelText {
                        y: 85
                        width: parent.width
                        text: {
                            if (modelData.missing) return "原片已移动或缺失"
                            if (tile.proxyLabel) return tile.proxyLabel + (modelData.width ? " · " + modelData.width + " × " + modelData.height : "")
                            if (modelData.width) return modelData.width + " × " + modelData.height
                            return ({"audio":"音频", "subtitle":"字幕", "text":"文档"})[modelData.kind] || "素材"
                        }
                        rightPadding: retryProxy.visible ? retryProxy.width : 0
                        color: Theme.secondary
                        font.pixelSize: 10
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.controlRadius
                        color: Theme.primary
                        opacity: tileMouse.pressed ? .16 : tileMouse.containsMouse ? .055 : 0
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        id: tileMouse
                        ToolTip.visible: containsMouse
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool playable: ["video", "audio", "image"].includes(modelData.kind)
                        property bool placeable: playable || ["subtitle", "text"].includes(modelData.kind)
                        drag.target: placeable && pressedButtons === Qt.LeftButton ? assetDrag : null
                        drag.smoothed: false
                        ToolTip.text: placeable ? "拖到时间线，右键打开素材菜单" : "双击显示文件"
                        function moveDrag(x, y) {
                            const point = mapToItem(root, x, y)
                            assetDrag.x = point.x
                            assetDrag.y = point.y
                        }
                        onPressed: mouse => {
                            if (mouse.button === Qt.LeftButton && placeable) {
                                assetDrag.draggedAssetId = modelData.id
                                assetDrag.draggedAssetTrack = ["subtitle", "text"].includes(modelData.kind) ? "subtitle"
                                    : modelData.kind === "audio" ? "audio" : "video"
                                assetDrag.draggedStickerId = ""
                                assetDrag.assetName = modelData.name
                                moveDrag(mouse.x, mouse.y)
                            }
                        }
                        drag.onActiveChanged: {
                            if (drag.active && !root.interactionLocked) assetDrag.Drag.start(Qt.CopyAction)
                        }
                        onReleased: mouse => {
                            if (assetDrag.Drag.active) {
                                moveDrag(mouse.x, mouse.y)
                                assetDrag.Drag.drop()
                            }
                        }
                        onCanceled: if (assetDrag.Drag.active) assetDrag.Drag.cancel()
                        onClicked: mouse => {
                            if (mouse.button === Qt.RightButton)
                                assetMenu.popup()
                        }
                        onPressAndHold: assetMenu.popup()
                        onDoubleClicked: mouse => {
                            if (mouse.button !== Qt.LeftButton)
                                return
                            if (playable)
                                studio.perform("addClip", {
                                    assetId: modelData.id
                                })
                            else
                                studio.showFile(modelData.path)
                        }
                    }
                    ActionButton {
                        id: retryProxy
                        objectName: "retryProxy-" + modelData.id
                        visible: modelData.proxyState === "failed" && !modelData.missing
                        anchors.right: parent.right
                        y: 79
                        text: "重试"
                        hint: modelData.proxyError || "重新生成预览代理"
                        plain: true
                        implicitHeight: 23
                        onClicked: studio.retryProxy(modelData.id)
                    }
                    AntMenu {
                        id: assetMenu
                        AntMenuItem {
                            text: "添加到时间线"
                            enabled: ["video", "audio", "image"].includes(modelData.kind)
                            onTriggered: studio.perform("addClip", {
                                assetId: modelData.id
                            })
                        }
                        AntMenuItem {
                            text: "添加到新视频轨道"
                            visible: ["video", "image"].includes(modelData.kind)
                            onTriggered: studio.perform("addClip", {
                                assetId: modelData.id, newVideoLane: true, startMs: media.positionMs
                            })
                        }
                        AntMenuItem {
                            text: "重新关联原片…"
                            onTriggered: root.host.relink(modelData.id)
                        }
                        AntMenuItem {
                            text: "显示文件位置"
                            onTriggered: studio.showFile(modelData.path)
                        }
                    }
                }
                Column {
                    anchors.centerIn: parent
                    visible: bin.count === 0
                    spacing: 9
                    LabelText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: term.text ? "没有匹配素材" : "暂无素材"
                        color: Theme.secondary
                    }
                    ActionButton {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: !term.text
                        glyph: "editPlus1"
                        text: "导入素材"
                        onClicked: root.host.pick(false)
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    z: 5
                    visible: binDrop.containsDrag
                    color: "transparent"; border.width: 2; border.color: Theme.focus; radius: 6
                }
                DropArea {
                    id: binDrop
                    objectName: "mediaBinDrop"
                    parent: bin
                    anchors.fill: parent
                    enabled: !root.interactionLocked && !studio.busy
                    onEntered: drag => { if (!drag.hasUrls) drag.accepted = false }
                    onDropped: d => {
                        if (d.hasUrls) {
                            studio.importBinUrls(d.urls)
                            d.accept(Qt.CopyAction)
                        }
                    }
                }
            }
            ListView {
                visible: studio.panel === "字幕"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: (studio.project.clips || []).filter(c => c.track === "subtitle" && (c.text || "").includes(term.text))
                delegate: ActionButton {
                    required property var modelData
                    width: ListView.view.width
                    text: root.host.formatTime(modelData.startMs) + "   " + modelData.text
                    active: timeline.selection === modelData.id
                    onClicked: {
                        timeline.selection = modelData.id
                        media.seek(modelData.startMs)
                    }
                }
            }
        }
    }
    Panel {
        id: playerPane
        objectName: "playerPane"
        HoverHandler {
            onHoveredChanged: if (hovered && !root.interactionLocked) playerPane.forceActiveFocus(Qt.MouseFocusReason)
        }
        parent: root.workspaceLayout === "portraitLeft" ? leftDock : root.workspaceLayout === "portraitRight" ? rightDock : playerDock
        anchors.fill: parent
        visible: !root.playerFocused
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 9
                LabelText {
                    text: media.durationMs > 0 ? "播放器 · " + studio.project.fps + " fps" : "播放器"
                    font.weight: Font.DemiBold
                }
                Item { Layout.fillWidth: true }
                ActionButton {
                    objectName: "douyinPreviewAction"
                    text: "抖音预览"
                    plain: true
                    implicitHeight: 26
                    enabled: media.durationMs > 0
                    onClicked: douyinPreview.open()
                }
                AntComboBox {
                    objectName: "previewQuality"
                    Accessible.name: "预览画质"
                    implicitWidth: 112
                    implicitHeight: 26
                    textRole: "label"
                    model: [{id: "480", label: "480p"}, {id: "720", label: "720p"}, {id: "original", label: "原始画质"}]
                    currentIndex: Math.max(0, model.findIndex(choice => choice.id === studio.previewQuality))
                    onActivated: index => studio.previewQuality = model[index].id
                    ToolTip.visible: hovered
                    ToolTip.text: "预览画质"
                }
                ActionButton {
                    objectName: "playerFullscreen"
                    hint: "播放器全屏"
                    enabled: media.durationMs > 0
                    glyph: "editFit"
                    plain: true
                    implicitHeight: 24
                    onClicked: root.togglePlayerFocus()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.inset
                PreviewSurface {
                    anchors.fill: parent
                    engine: visible ? media : null
                    visible: media.durationMs > 0 && !douyinPreview.visible
                }
                StickerOverlay {
                    objectName: "stickerCanvasOverlay"
                    anchors.centerIn: parent
                    readonly property real aspect: (studio.project.width || 16) / (studio.project.height || 9)
                    width: Math.min(parent.width, parent.height * aspect)
                    height: width / aspect
                    sticker: timeline.selected.track === "sticker" ? timeline.selected : ({})
                    positionMs: media.positionMs
                    visible: !!sticker.id && !sticker.disabled && !media.playing && !root.interactionLocked
                        && positionMs >= sticker.startMs && positionMs < sticker.startMs + sticker.durationMs
                }
                LabelText {
                    anchors.centerIn: parent
                    visible: !media.durationMs
                    text: "暂无预览"
                    color: Theme.secondary
                }
            }
            AntSlider {
                objectName: "previewProgress"
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                from: 0
                to: Math.max(1, media.durationMs)
                value: media.positionMs
                onPressedChanged: pressed ? media.beginScrub() : media.endScrub()
                onMoved: media.scrubTo(value)
                implicitHeight: 20
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 5
                spacing: 1
                LabelText {
                    text: root.timecode(media.hoverPositionMs >= 0 ? media.hoverPositionMs : media.positionMs) + " / " + root.timecode(media.durationMs)
                    font.pixelSize: 10
                    Layout.fillWidth: true
                }
                ActionButton {
                    glyph: "editPrev"
                    plain: true
                    hint: "上一帧"
                    enabled: media.durationMs > 0
                    onClicked: media.seek(Math.max(0, media.positionMs - 1000 / (studio.project.fps || 25)))
                }
                ActionButton {
                    glyph: media.playing ? "" : "editPlay"
                    text: media.playing ? "Ⅱ" : ""
                    primary: true
                    enabled: media.durationMs > 0
                    hint: "播放或暂停"
                    onClicked: media.playPause()
                }
                ActionButton {
                    glyph: "editNext"
                    plain: true
                    hint: "下一帧"
                    enabled: media.durationMs > 0
                    onClicked: media.seek(media.positionMs + 1000 / (studio.project.fps || 25))
                }
            }
        }
    }
    ClipInspector {
        id: inspector
        objectName: "inspectorPane"
        parent: root.workspaceLayout === "inspector" ? rightDock : inspectorDock
        anchors.fill: parent
        host: root.host
        clip: timeline.selected
        onReadingRequested: (clipId, source) => root.readingSources.set(clipId, source)
        onEditCanvas: root.editCanvas()
        onTrimClip: {
            trimIn.text = String(timeline.selected.inMs || 0)
            trimLen.text = String(timeline.selected.durationMs)
            trim.open()
        }
    }
    Timeline {
        id: timeline
        objectName: "timelinePane"
        parent: timelineDock
        anchors.fill: parent
        host: root.host
        onStickerDropped: (templateId, at, placement) => root.insertSticker(templateId, at, placement)
        onEditTransition: inspector.tab = "转场"
        interactionLocked: root.interactionLocked || !root.canShowEdit
    }
    component ClipFlight: ResultFlight {
        property var expected
        property string projectId
    }
    ResultFlight { id: structureFlight }
    ClipFlight { id: voiceFlight; objectName: "voiceResultFlight" }
    ClipFlight { id: captionFlight; objectName: "captionResultFlight" }
    ClipChangeFeedback {
        id: propertyFlight
        objectName: "clipPropertyFlight"
        editor: root
        inspectorView: inspector
        timelineView: timeline
    }
    AssistantEditShield {
        id: shield
        objectName: "assistantEditShield"
        parent: workArea
        anchors.fill: parent
        z: 10
        projectId: studio.project.id || ""
        jobs: studio.jobs
        clips: studio.project.clips || []
        assets: studio.assets
    }
    AntDialog {
        id: canvasDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        acceptEnabled: frameWidth.acceptableInput && frameHeight.acceptableInput &&
                       (automaticFrameRate.checked || frameRate.acceptableInput)
        title: "画布设置"
        width: 290
        standardButtons: Dialog.Ok | Dialog.Cancel
        ColumnLayout {
            width: parent.width
            LabelText {
                text: "宽度（像素）"
            }
            AntField {
                id: frameWidth
                Layout.fillWidth: true
                validator: IntValidator {
                    bottom: 2
                    top: 8192
                }
            }
            LabelText {
                text: "高度（像素）"
            }
            AntField {
                id: frameHeight
                Layout.fillWidth: true
                validator: IntValidator {
                    bottom: 2
                    top: 8192
                }
            }
            LabelText {
                text: "帧率（fps）"
            }
            AntCheckBox {
                id: automaticFrameRate
                text: "跟随素材帧率"
            }
            AntField {
                id: frameRate
                Layout.fillWidth: true
                readOnly: automaticFrameRate.checked
                validator: IntValidator {
                    bottom: 1
                    top: 120
                }
            }
        }
        onAccepted: {
            const fields = {
                width: Number(frameWidth.text),
                height: Number(frameHeight.text),
                fpsAutomatic: automaticFrameRate.checked
            }
            if (!fields.fpsAutomatic) fields.fps = Number(frameRate.text)
            studio.perform("resize", fields)
        }
    }
    AntDialog {
        id: trim
        anchors.centerIn: Overlay.overlay
        modal: true
        acceptEnabled: trimIn.acceptableInput && trimLen.acceptableInput
        title: "修剪片段"
        standardButtons: Dialog.Ok | Dialog.Cancel
        ColumnLayout {
            LabelText {
                text: "素材入点（毫秒）"
            }
            AntField {
                id: trimIn
                validator: IntValidator {
                    bottom: 0
                }
            }
            LabelText {
                text: "片段时长（毫秒）"
            }
            AntField {
                id: trimLen
                validator: IntValidator {
                    bottom: 1
                }
            }
        }
        onAccepted: if (trimIn.acceptableInput && trimLen.acceptableInput)
            studio.perform("trim", {
                clipId: timeline.selection,
                inMs: Number(trimIn.text),
                durationMs: Number(trimLen.text)
            })
    }
}

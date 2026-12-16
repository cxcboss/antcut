import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0
import QtCore
import "PreviewTime.js" as PreviewTime

Item {
    id: root
    readonly property bool modalOpen: douyinPreview.visible || canvasDialog.visible || trim.visible || proposalPreview.visible ||
        sourceRecognition.visible || selectedEntry.cycleActive || assistantPane?.ordinaryDraftModalOpen === true
    NormalRolePopupScope { id: normalEditorMenus }
    readonly property bool normalRoleEditorOverlay: normalEditorMenus.engaged || normalDouyin.engaged || normalCanvas.engaged ||
        normalTrim.engaged || normalProposal.engaged || normalInterrupt.engaged
    readonly property bool normalRoleShortcutBlocked: studio.normalRoleUiEnabled === true &&
        (normalRoleEditorOverlay || assistantPane.normalRoleLocalOverlay || assistantPane.normalRoleReviewShortcutLock ||
         sourceRecognition.popupCycleActive || !!sourceRecognition.normalCycle)
    readonly property bool normalRoleOwnedOverlay: host.editorObscured === true || host.normalRoleOverlayBlocked === true ||
        playerFocused || normalRoleEditorOverlay
    NormalRolePopupFence { id: normalDouyin; target: douyinPreview }
    NormalRolePopupFence { id: normalCanvas; target: canvasDialog }
    NormalRolePopupFence { id: normalTrim; target: trim }
    NormalRolePopupFence { id: normalProposal; target: proposalPreview }
    NormalRolePopupFence { id: normalInterrupt; target: shield.interruptConfirmation }
    function restoreNormalRoleDraftFocus(scope) {
        if (!sourceRecognition.normalOwnerAvailable || root.modalOpen || studio.projectId !== scope) return
        const focusAtClose = root.host.activeFocusItem
        let owner = focusAtClose
        while (owner && owner !== sourceRecognition.contentItem) owner = owner.parent
        if (focusAtClose && focusAtClose !== root.host.contentItem && focusAtClose.objectName !== "assistantDraft" && !owner) return
        Qt.callLater(() => {
            if (root.host.activeFocusItem === focusAtClose && sourceRecognition.normalOwnerAvailable &&
                !root.modalOpen && studio.projectId === scope) assistantPane.focusDraft()
        })
    }
    // A verified ordinary queue can be presented independently of the
    // experimental recognition dialog or selection in the material bin.
    property var entryQueueView: ({})
    property Item entryReturnFocus: null
    readonly property bool hasEntryQueue: studio.sourceRecognitionUiEnabled === false &&
        entryQueueView.projectId === studio.projectId && entryQueueView.entryQueue === true &&
        entryQueueView.selectedQueue === true && !!entryQueueView.queueId
    readonly property bool entryQueueActive: hasEntryQueue && entryQueueView.active === true
    function refreshEntryQueue() {
        const project = studio.projectId
        if (!root.visible || !root.host.editing || !project || studio.sourceRecognitionUiEnabled !== false) {
            entryQueueView = ({})
            return
        }
        if (!selectedEntry.cycleActive && !entryQueueActive && !shield.activeJob.sourceUnderstandingQueue &&
                !(importTools.showSelection && mediaPanel.visible)) return
        const view = studio.sourceRecognitionView()
        entryQueueView = view.projectId === project && studio.projectId === project ? view : ({})
    }
    function refreshEntryQueueSoon() { Qt.callLater(refreshEntryQueue) }
    onVisibleChanged: refreshEntryQueueSoon()
    function openSelectedRecognition(key, control) {
        if (root.modalOpen || !selectedEntry.ownerAvailable) return
        if (key) {
            refreshEntryQueue()
            if (!hasEntryQueue || key !== entryQueueView.queueId) return
        }
        entryReturnFocus = control
        if (!selectedEntry.present(studio.projectId, key)) entryReturnFocus = null
    }
    property var proposalBackend: studio
    readonly property real proposalNoticeInset: assistantDock.visible && assistantPane.proposals.length
        ? assistantDock.width + 8 * assistantDock.reveal : 0
    readonly property alias douyinActionNotice: douyinPreview.actionNotice
    objectName: "editingWorkspace"
    clip: assistantDock.reveal < 1 && assistantDock.visible
    required property var host
    readonly property alias activeJob: shield.activeJob
    readonly property bool interactionLocked: shield.blocksInput
    readonly property bool nativeInspectorDialogOpen: inspector.nativeColorDialogOpen
    readonly property bool readOnlyPreview: shield.previewAvailable
    readonly property int assistantStatusHeight: shield.statusHeight
    property var snapshots: null
    property int observedRevision: -1
    readonly property bool followingAssistant: studio.busy
    property bool assistantVisible: true
    readonly property bool assistantFocused: assistantVisible && assistantDock.activeFocus
    readonly property bool compactWorkbench: workArea.width > 0 && workArea.width < Theme.workbenchWideThreshold
    property string compactPanel: "media"
    function showToolPane(name, focus = false) {
        if (name !== "media" && name !== "inspector") return
        compactPanel = name
        if (focus && compactWorkbench) {
            if (name === "media") mediaPanel.forceActiveFocus(Qt.ShortcutFocusReason)
            else inspector.forceActiveFocus(Qt.ShortcutFocusReason)
        }
    }
    onCompactWorkbenchChanged: {
        if (!compactWorkbench) {
            // The narrow two-pane geometry must never overwrite a wide layout.
            Qt.callLater(() => {
                if (compactWorkbench || !layoutReady) return
                const dockState = layoutSettings.value(workspaceLayout + "/" + docks.objectName, "")
                if (dockState) docks.restoreState(dockState)
                const state = layoutSettings.value(workspaceLayout + "/" + top.objectName, "")
                if (state) top.restoreState(state)
                else {
                    materialDock.SplitView.preferredWidth = Qt.binding(() => top.width * (root.portrait ? .48 : workspaceLayout === "inspector" ? .43 : .29))
                    inspectorDock.SplitView.preferredWidth = Qt.binding(() => top.width * (workspaceLayout === "media" ? .42 : .29))
                }
            })
        }
    }
    function toggleAssistant() {
        assistantVisible = !assistantVisible
        layoutSettings.setValue("aiDock/visible", assistantVisible)
        layoutSettings.sync()
        if (assistantVisible) Qt.callLater(() => {
            if (root.visible && root.assistantVisible && !root.modalOpen) assistantPane.focusDraft()
        })
    }
    property bool ready: false
    property string observedProject: ""
    property string highlightedAsset: ""
    property var binSelection: []
    property string binSelectionAnchor: ""
    readonly property bool canDeleteBinSelection: bin.visible && binSelection.length > 0
    function clearBinSelection() {
        binSelection = []
        binSelectionAnchor = ""
    }
    function selectBinAsset(id, modifiers) {
        if (!id || studio.busy || root.interactionLocked) return
        const extend = !!(modifiers & Qt.ShiftModifier), toggle = !!(modifiers & Qt.ControlModifier)
        const visibleIds = Array.from(bin.filteredIds)
        const from = visibleIds.indexOf(binSelectionAnchor), to = visibleIds.indexOf(id)
        let ids = [id], anchor = id
        if (extend && from >= 0 && to >= 0) {
            ids = visibleIds.slice(Math.min(from, to), Math.max(from, to) + 1)
            anchor = binSelectionAnchor
        } else if (toggle) {
            ids = binSelection.includes(id) ? binSelection.filter(selected => selected !== id) : [...binSelection, id]
            if (!ids.includes(anchor)) anchor = ids[ids.length - 1] || ""
        }
        timeline.selectOne("")
        binSelection = ids
        binSelectionAnchor = anchor
        bin.forceActiveFocus(Qt.MouseFocusReason)
    }
    function deleteBinSelection() {
        if (!canDeleteBinSelection || studio.busy || root.interactionLocked) return
        const ids = Array.from(binSelection)
        if (ids.includes(sourceAsset.id)) clearSourcePreview()
        studio.perform("removeAssets", {assetIds: ids})
    }
    readonly property bool transitionBin: studio.panel === "转场"
    readonly property bool audioLibraryVisible: studio.panel === "音频" && audioLibrary.mode !== "project"
    readonly property bool canShowEdit: visible && host.editing && !host.editorObscured && !playerFocused && !douyinPreview.visible &&
                                         !canvasDialog.visible && !trim.visible && !proposalPreview.visible
    readonly property var readingSources: new Map()
    property var pinnedAsset: ({})
    property var skimAsset: ({})
    property int skimPosition: 0
    readonly property var sourceAsset: skimAsset.id ? skimAsset : pinnedAsset
    readonly property var sourcePlayer: sourceFrame.player
    readonly property bool showSource: !!sourceAsset.id
    function skimSource(asset, fraction) {
        if (asset.missing || asset.kind !== "video" || assetDrag.Drag.active || bin.moving) return
        const position = Math.round(Math.max(0, Math.min(1, fraction)) * Math.max(0, asset.durationMs - 1))
        if (skimAsset.id === asset.id && skimPosition === position) return
        if (skimAsset.id !== asset.id) {
            studio.requestPreviewProxy(asset.id)
            asset = studio.assetById(asset.id)
        }
        if (skimAsset.id !== asset.id || skimAsset.path !== asset.path ||
            skimAsset.proxyPath !== asset.proxyPath || skimAsset.thumbnail !== asset.thumbnail) skimAsset = asset
        skimPosition = position
        sourceFrame.requestFrame(asset, position)
    }
    function clearSourceSkim(assetId = "") {
        if (!skimAsset.id || (assetId && skimAsset.id !== assetId)) return
        skimAsset = ({})
        if (pinnedAsset.kind === "image") sourceFrame.requestFrame(pinnedAsset, 0)
        else sourceFrame.clearFrame()
    }
    function pinSource(asset) {
        if (asset.missing || !["video", "image", "audio"].includes(asset.kind)) return
        const position = skimAsset.id === asset.id ? skimPosition : 0
        if (asset.kind === "video") {
            studio.requestPreviewProxy(asset.id)
            asset = studio.assetById(asset.id)
        }
        if (asset.kind !== "image" && !sourcePlayer.openSource(asset)) {
            clearSourcePreview()
            return
        }
        if (media.playing) media.playPause()
        media.clearHoverPreview()
        pinnedAsset = asset
        clearSourceSkim()
        if (asset.kind === "image") {
            sourcePlayer.closeSource()
            sourceFrame.requestFrame(asset, 0)
        } else sourcePlayer.seek(position)
    }
    function clearSourcePreview() {
        if (pinnedAsset.id) sourcePlayer.closeSource()
        pinnedAsset = ({})
        clearSourceSkim()
        sourceFrame.clearFrame()
    }
    function togglePreviewPlayback() {
        clearSourceSkim()
        if (pinnedAsset.id && sourcePlayer.durationMs > 0) sourcePlayer.playPause()
        else timeline.playAtPointer()
    }
    Connections {
        target: media
        enabled: !!root.pinnedAsset.id
        function onPositionChanged() {
            if (root.pinnedAsset.id) root.clearSourcePreview()
        }
        function onPlayingChanged() {
            if (media.playing && root.pinnedAsset.id) root.clearSourcePreview()
        }
        function onHoverPositionChanged() {
            if (media.hoverPositionMs >= 0 && root.pinnedAsset.id) root.clearSourcePreview()
        }
    }
    function stickerDesign(templateId) {
        return (studio.stickerPresets || []).find(p => p.id === templateId)?.design || {stickerId: templateId}
    }
    function insertSticker(templateId, at, placement) {
        if (interactionLocked || studio.editBlocked) return
        const count = (studio.project.clips || []).length
        const fields = Object.assign({}, stickerDesign(templateId), placement || {}, {startMs: at})
        if (fields.stickerId === "generated" && fields.graphic) {
            delete fields.stickerId
            studio.perform("createGraphic", fields)
        } else studio.perform("addSticker", fields)
        const clips = studio.project.clips || []
        if (clips.length === count + 1) {
            studio.selectedClipId = clips[clips.length - 1].id
            media.seek(at)
        }
    }
    component EditorHover: HoverHandler {
        onHoveredChanged: if (hovered && point.pressedButtons === Qt.NoButton) root.takeEditorFocus(parent)
        // The composer can keep focus through IME composition or a popup.
        // The next move within this pane should work without crossing the divider again.
        onPointChanged: if (hovered && root.assistantFocused && point.pressedButtons === Qt.NoButton &&
                            parent.contains(point.position)) root.takeEditorFocus(parent)
    }
    function takeEditorFocus(target) {
        if (!assistantFocused || !host.active || !host.editing || modalOpen || normalRoleOwnedOverlay ||
                normalRoleShortcutBlocked || host.activeFocusItem?.inputMethodComposing) return
        // Transfer real keyboard focus so a TextArea cannot consume shortcut overrides
        // or receive ordinary keystrokes while its conversation is dimmed.
        target.forceActiveFocus(Qt.MouseFocusReason)
        studio.reportEditorFocusTransfer(target.activeFocus, false)
    }
    function keepFocusOnChat() {
        if (!interactionLocked) return
        for (let item = host.activeFocusItem; item; item = item.parent) {
            if (item === playerPane && readOnlyPreview) return
            if (item === workArea || item === focusPane) {
                if (assistantVisible) assistantPane.focusDraft()
                else root.host.contentItem.forceActiveFocus(Qt.ShortcutFocusReason)
                return
            }
        }
    }
    onInteractionLockedChanged: {
        if (interactionLocked) clearSourcePreview()
        if (interactionLocked && playerFocused) togglePlayerFocus()
        if (interactionLocked && assetDrag.Drag.active) assetDrag.Drag.cancel()
        if (interactionLocked && !readOnlyPreview && media.playing) media.playPause()
        keepFocusOnChat()
    }
    onReadOnlyPreviewChanged: {
        if (interactionLocked && !readOnlyPreview && media.playing) media.playPause()
        if (interactionLocked && !readOnlyPreview && media.scrubbing) media.endScrub()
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
    function followEdits(preserveSelection = false) {
        const pid = studio.project.id || ""
        const revision = studio.project.revision || 0
        const previous = pid === observedProject ? snapshots : null
        observedProject = pid
        if (!followingAssistant) {
            snapshots = null
            observedRevision = -1
            return
        }
        if (previous && observedRevision === revision) return
        const next = {}
        let changed = null
        for (const c of (studio.project.clips || [])) {
            const signature = JSON.stringify(c)
            next[c.id] = signature
            if (previous && previous[c.id] !== signature)
                changed = c
        }
        if (changed) {
            if (!preserveSelection) timeline.selection = changed.id
            highlightedAsset = changed.assetId || ""
            media.seek(changed.startMs)
        }
        snapshots = next
        observedRevision = revision
    }
    onFollowingAssistantChanged: followEdits()
    Component.onCompleted: {
        ready = true
        followEdits()
        refreshEntryQueueSoon()
        initialLayout.start()
    }
    Timer {
        id: initialLayout
        interval: 0
        onTriggered: root.selectLayout(layoutSettings.value("selected", "default"))
    }
    Connections {
        target: studio
        enabled: root.ready
        function onProjectChanged() {
            root.refreshEntryQueueSoon()
            if (root.observedProject !== studio.projectId) {
                root.clearSourcePreview()
                root.clearBinSelection()
                root.readingSources.clear()
                root.clearEditResult()
                if (assetDrag.Drag.active) assetDrag.Drag.cancel()
                timeline.resetProjectView()
                inspector.tab = ""
                root.compactPanel = "media"
                term.clear()
                bin.positionViewAtBeginning()
                audioLibrary.resetProjectView()
                stickerLibrary.resetProjectView()
                transitions.resetProjectView()
                if (root.playerFocused) root.togglePlayerFocus()
                if (douyinPreview.visible) douyinPreview.close()
                if (canvasDialog.visible) canvasDialog.close()
                if (trim.visible) trim.close()
                if (proposalPreview.visible) proposalPreview.close()
            } else {
                for (const f of [voiceFlight, captionFlight])
                    if (f.destination && !root.sameWrite(f.projectId, f.expected)) f.stop()
                if (propertyFlight.destination && !propertyFlight.stillApplies()) propertyFlight.stop()
            }
            root.followEdits(studio.ownNormalRoleProjectPresentation())
        }
        function onSourceRecognitionChanged() { root.refreshEntryQueueSoon() }
        function onSettingsChanged() { root.refreshEntryQueueSoon() }
        function onAssetCatalogChanged() { root.refreshEntryQueueSoon() }
        function onPanelChanged() { root.refreshEntryQueueSoon() }
        function onJobsChanged() {
            if (root.entryQueueActive || shield.activeJob.sourceUnderstandingQueue) root.refreshEntryQueueSoon()
        }
        function onSelectionChanged() {
            if (studio.selectedClipId && root.binSelection.length > 0) root.clearBinSelection()
            if (studio.selectedClipId && !root.interactionLocked) root.showToolPane("inspector")
        }
        function onAssetsChanged() {
            if (!root.sourceAsset.id) return
            const source = studio.assetById(root.sourceAsset.id)
            if (!source.id || source.missing || source.path !== root.sourceAsset.path) root.clearSourcePreview()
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
        if (studio.editBlocked) return
        const at = media.positionMs
        if (media.playing) media.playPause()
        if (studio.addCaption("默认字幕", at)) {
            const pid = studio.project.id, clip = clipById(studio.selectedClipId)
            if (canShowEdit && clip) {
                deliver(captionFlight, source, clip, "添加字幕", false)
                showNotice("字幕已写入", clip.startMs, () => sameWrite(pid, clip))
            }
            root.showToolPane("inspector")
            inspector.tab = "文本"
            if (clip) Qt.callLater(() => {
                if (inspector.clipId === clip.id && inspector.activeTab === "文本") inspector.focusCaption()
            })
        }
    }
    function editCanvas() {
        if (studio.editBlocked || interactionLocked) return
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
            studio.reportPreviewMode(false, false)
            host.visibility = previousVisibility
            if (previousFocusItem?.visible && previousFocusItem.enabled)
                previousFocusItem.forceActiveFocus()
            previousFocusItem = null
            return
        }
        if (interactionLocked) {
            studio.reportPreviewMode(false, true)
            host.showNotice("AI 正在操作", "info", 1300)
            return
        }
        clearSourcePreview()
        previousVisibility = host.visibility
        previousFocusItem = host.activeFocusItem
        media.clearHoverPreview()
        playerFocused = true
        studio.reportPreviewMode(true, false)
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
        host: root.host
        videoAspect: (studio.project.width || 16) / (studio.project.height || 9)
    }
    PendingProposalPreview {
        id: proposalPreview
        backend: root.proposalBackend
        timelinePlayer: media
        sourcePlayer: root.sourcePlayer
        currentProjectId: studio.project.id || ""
        fallbackFocus: () => { if (root.assistantVisible && root.visible) assistantPane.focusDraft() }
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
        Component.onCompleted: {
            root.assistantVisible = value("aiDock/visible", true)
            compactTools.SplitView.preferredWidth = Math.max(Theme.inspectorMinimumWidth,
                Number(value("compactTools/width", Theme.compactToolsWidth)) || Theme.compactToolsWidth)
        }
    }
    function rememberLayout() {
        if (!layoutReady)
            return
        if (compactWorkbench) layoutSettings.setValue("compactTools/width", compactTools.width)
        for (const view of [outer, docks, rows, top]) {
            if (compactWorkbench && (view === top || view === docks)) continue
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
        assistantDock.SplitView.preferredWidth = initial(outer, () => Math.max(240, root.width * .24))
        leftDock.SplitView.preferredWidth = initial(docks, () => docks.width * (workspaceLayout === "media" ? .37 : .32))
        rightDock.SplitView.preferredWidth = initial(docks, () => docks.width * (workspaceLayout === "inspector" ? .37 : .32))
        timelineDock.SplitView.preferredHeight = initial(rows, () => rows.height * (workspaceLayout === "audio" ? .48 : .31))
        materialDock.SplitView.preferredWidth = initial(top, () => top.width * (portrait ? .48 : workspaceLayout === "inspector" ? .43 : .29))
        inspectorDock.SplitView.preferredWidth = initial(top, () => top.width * (workspaceLayout === "media" ? .42 : .29))
        for (const view of views) {
            const state = stored[view.objectName]
            if (compactWorkbench && (view === top || view === docks)) continue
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
        objectName: "assistantSplitRightV1"
        anchors.fill: parent
        // SplitView caches the handle width. Slide its last six pixels out
        // with the dock so hiding the handle cannot bump the work area.
        anchors.rightMargin: assistantDock.visible ? -Math.round(6 * (1 - assistantDock.reveal)) : 0
        handle: Divider { enabled: assistantDock.reveal === 1 }
        onResizingChanged: if (!resizing) root.rememberLayout()
        Item {
            id: workArea
            objectName: "workArea"
            SplitView.fillWidth: true
            SplitView.minimumWidth: Math.min(Theme.workbenchMinimumWidth, root.width * .73)

            EditorHover { enabled: !root.interactionLocked }
            SplitView {
                id: docks
                objectName: "workspaceSplit"
                anchors.fill: parent
                handle: Divider {}
                onResizingChanged: if (!resizing) root.rememberLayout()
                Item {
                    id: leftDock
                    visible: !root.compactWorkbench && (root.workspaceLayout === "portraitLeft" || root.workspaceLayout === "media")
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
                        objectName: "upperSplitV2"
                        SplitView.fillHeight: true
                        SplitView.minimumHeight: 166
                        handle: Divider {}
                        onResizingChanged: if (!resizing) root.rememberLayout()
                        Item {
                            id: compactTools
                            objectName: "compactToolDock"
                            visible: root.compactWorkbench
                            SplitView.minimumWidth: Theme.inspectorMinimumWidth
                            SplitView.preferredWidth: Theme.compactToolsWidth
                            SplitView.maximumWidth: Math.max(Theme.inspectorMinimumWidth, top.width - Theme.previewMinimumWidth - 8)
                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    ActionButton {
                                        objectName: "compactMediaTab"
                                        Layout.fillWidth: true
                                        text: "素材"
                                        active: root.compactPanel === "media"
                                        Accessible.checkable: true
                                        Accessible.checked: active
                                        onClicked: root.showToolPane("media", true)
                                    }
                                    ActionButton {
                                        objectName: "compactInspectorTab"
                                        Layout.fillWidth: true
                                        text: "属性"
                                        active: root.compactPanel === "inspector"
                                        Accessible.checkable: true
                                        Accessible.checked: active
                                        onClicked: root.showToolPane("inspector", true)
                                    }
                                }
                                Item {
                                    id: compactToolHost
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                }
                            }
                        }
                        Item {
                            id: materialDock
                            visible: !root.compactWorkbench && root.workspaceLayout !== "media"
                            SplitView.minimumWidth: 165
                        }
                        Item {
                            id: playerDock
                            visible: root.compactWorkbench || !root.portrait
                            SplitView.fillWidth: true
                            SplitView.minimumWidth: root.compactWorkbench ? Theme.previewMinimumWidth : 154
                        }
                        Item {
                            id: inspectorDock
                            visible: !root.compactWorkbench && root.workspaceLayout !== "inspector"
                            SplitView.fillWidth: root.portrait && !root.compactWorkbench
                            SplitView.minimumWidth: Theme.inspectorMinimumWidth
                        }
                    }
                    Item {
                        id: timelineDock
                        SplitView.minimumHeight: 142
                    }
                }
                Item {
                    id: rightDock
                    visible: !root.compactWorkbench && (root.workspaceLayout === "portraitRight" || root.workspaceLayout === "inspector")
                    SplitView.minimumWidth: Theme.inspectorMinimumWidth
                }
            }
        }
        FocusScope {
            id: assistantDock
            objectName: "assistantDock"
            // Keep preferredWidth (and the user's dragged width) intact. Only
            // the visible slice and divider participate in the animated split.
            readonly property real openMinimum: Math.min(178, root.width * .20)
            readonly property real openMaximum: Math.max(openMinimum,
                Math.min(root.width * .40, root.width - workArea.SplitView.minimumWidth - 8))
            readonly property real openWidth: Math.max(openMinimum, Math.min(openMaximum, SplitView.preferredWidth))
            property real reveal: root.assistantVisible ? 1 : 0
            visible: root.assistantVisible || reveal > 0
            enabled: root.assistantVisible
            clip: reveal < 1
            Behavior on reveal {
                enabled: root.ready && root.visible && !Theme.reduceMotion
                NumberAnimation { duration: 340; easing.type: Easing.InOutSine }
            }
            SplitView.minimumWidth: reveal === 1 ? openMinimum : Math.round(openWidth * reveal)
            SplitView.maximumWidth: reveal === 1 ? openMaximum : Math.round(openWidth * reveal)
            Chat {
                id: assistantPane
                objectName: "projectAssistantPane"
                // Move as a single surface. Never rewrap the conversation to the
                // narrow intermediate width or recreate its responsive controls.
                anchors.left: parent.left
                width: assistantDock.openWidth
                height: parent.height
                host: root.host
                projectChat: true
                ordinaryAllScopeAvailable: root.binSelection.length === 0
                otherNormalRoleModalActive: root.normalRoleOwnedOverlay || sourceRecognition.popupCycleActive || selectedEntry.cycleActive
                selectedPlanBlockedByEditor: !root.visible || !root.assistantVisible || root.normalRoleOwnedOverlay ||
                    sourceRecognition.visible || sourceRecognition.popupCycleActive || !!sourceRecognition.normalCycle ||
                    selectedEntry.cycleActive || douyinPreview.visible || canvasDialog.visible || trim.visible ||
                    proposalPreview.visible || shield.interruptConfirmation.visible
                onOrdinaryRecognitionRequested: sourceRecognition.open()
                onNormalRoleRecognitionRequested: (scope, cycle) => {
                    if (!root.visible || !root.assistantVisible || !root.host.editing || studio.projectId !== scope ||
                        root.normalRoleOwnedOverlay || root.modalOpen || assistantPane.normalRoleLocalOverlay || assistantPane.normalReviewCycleActive || !sourceRecognition.openForNormalRole(scope, cycle)) {
                        studio.discardNormalRoleUi(cycle)
                        root.restoreNormalRoleDraftFocus(scope)
                    }
                }
                proposalBackend: root.proposalBackend
                onProposalPreviewRequested: (id, sourceControl) => proposalPreview.openFor(id, sourceControl)
                onStopRequested: shield.askToInterrupt()
            }
            // Visual only. The first click still reaches the composer, message or button.
            Rectangle {
                objectName: "assistantIdleShade"
                anchors.fill: assistantPane
                radius: assistantPane.radius
                color: Theme.dark ? Theme.previewFullscreenCanvas : Theme.strongLine
                enabled: false
                visible: opacity > 0
                opacity: root.assistantFocused ? 0 : (Theme.dark ? .4 : .28)
                Behavior on opacity {
                    enabled: !Theme.reduceMotion
                    NumberAnimation { duration: 110; easing.type: Easing.OutQuad }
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
        property string draggedTransitionId: ""
        property int transitionDuration: 0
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
                sticker: root.stickerDesign(assetDrag.draggedStickerId)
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
                const index = bin.filteredIds.indexOf(assetId)
                const tile = index < 0 ? null : bin.itemAtIndex(index)
                if (tile) importFlight.startFrom(binAction, tile,
                    count > 1 ? count + " 项素材" : tile.modelData.name, "editFilm")
            })
        }
    }
    Panel {
        id: mediaPanel
        objectName: "mediaBinPane"
        parent: root.compactWorkbench ? compactToolHost : root.workspaceLayout === "media" ? leftDock : materialDock
        visible: !root.compactWorkbench || root.compactPanel === "media"
        onVisibleChanged: if (visible) root.refreshEntryQueueSoon()
        anchors.fill: parent
        ColumnLayout {
            id: toolContent
            Connections {
                target: studio
                function onPanelChanged() {
                    if (toolContent.visible && !Theme.reduceMotion && !panelFade.running)
                        panelFade.start()
                }
            }
            NumberAnimation {
                id: panelFade
                target: toolContent
                property: "opacity"
                from: 0.82
                to: 1
                duration: Theme.dialogMotionMs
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
            AudioLibrary {
                id: audioLibrary
                normalRolePopupOwner: normalEditorMenus
                objectName: "audioLibrary"
                visible: studio.panel === "音频"
                Layout.fillWidth: true
                Layout.fillHeight: root.audioLibraryVisible
                canInsert: !root.interactionLocked && !studio.editBlocked
            }
            StickerBin {
                id: stickerLibrary
                normalRolePopupOwner: normalEditorMenus
                objectName: "stickerLibrary"
                visible: studio.panel === "贴纸"
                enabled: !root.interactionLocked && !studio.editBlocked
                Layout.fillWidth: true
                Layout.fillHeight: true
                dragProxy: assetDrag
                onInsert: templateId => root.insertSticker(templateId, media.positionMs)
            }
            TransitionBin {
                id: transitions
                normalRolePopupOwner: normalEditorMenus
                visible: root.transitionBin
                Layout.fillWidth: true
                Layout.fillHeight: true
                host: root.host
                dragProxy: assetDrag
                focusedCutId: timeline.selectedCut?.rightClipId || ""
                canEdit: !root.interactionLocked && !studio.editBlocked
            }
            RowLayout {
                id: importTools
                readonly property bool showSelection: studio.panel === "素材" && studio.sourceRecognitionUiEnabled === false
                readonly property real selectionWidth: selectedEntryOpen.implicitWidth +
                    (root.hasEntryQueue && !root.entryQueueActive ? selectedEntryResult.implicitWidth + selectedEntryActions.spacing : 0)
                readonly property bool wrapSelection: showSelection &&
                    width < binAction.implicitWidth + selectionWidth + 2 * spacing + Theme.controlSm * 3
                visible: !root.transitionBin && studio.panel !== "贴纸" && !root.audioLibraryVisible
                Layout.fillWidth: true
                ActionButton {
                    id: binAction
                    objectName: studio.panel === "字幕" ? "insertCaption" : "importAssets"
                    text: studio.panel === "字幕" ? "添加字幕" : "导入"
                    Layout.fillWidth: studio.panel === "字幕"
                    enabled: studio.panel === "字幕" ? !studio.editBlocked : !studio.busy
                    hint: studio.panel === "字幕" ? "在播放头处添加字幕" : ""
                    glyph: "editPlus1"
                    onClicked: studio.panel === "字幕" ? root.addSubtitle() : root.host.pick(false, true)
                }
                AntField {
                    id: term
                    objectName: "assetBinSearch"
                    visible: studio.panel !== "字幕"
                    glyph: "homeSearch"
                    Layout.fillWidth: true
                    implicitHeight: Theme.controlSm
                    placeholderText: "搜索" + (studio.panel || "素材")
                    selectByMouse: true
                    Layout.minimumWidth: 0
                }
                ActionButton {
                    objectName: "sourceRecognitionOpen"
                    visible: studio.panel === "素材" && studio.sourceRecognitionUiEnabled
                    text: "素材识别"
                    onClicked: sourceRecognition.open()
                }
            }
            // Only wrap when the search field would have less than three control widths.
            RowLayout {
                id: wrappedSelection
                visible: importTools.wrapSelection
                Layout.fillWidth: true
                RowLayout {
                    id: selectedEntryActions
                    parent: importTools.wrapSelection ? wrappedSelection : importTools
                    visible: importTools.showSelection
                    Layout.fillWidth: importTools.wrapSelection
                    spacing: 8
                    ActionButton {
                        id: selectedEntryOpen
                        objectName: "selectedRecognitionOpen"
                        Layout.fillWidth: importTools.wrapSelection
                        Layout.minimumWidth: Theme.controlSm
                        enabled: selectedEntry.ownerAvailable && (root.entryQueueActive || selectedEntry.pickerAvailable)
                        text: root.entryQueueActive ? "识别进度" : "选择素材"
                        onClicked: root.openSelectedRecognition(root.entryQueueActive ? root.entryQueueView.queueId : "", selectedEntryOpen)
                    }
                    ActionButton {
                        id: selectedEntryResult
                        objectName: "selectedRecognitionResult"
                        visible: root.hasEntryQueue && !root.entryQueueActive
                        Layout.minimumWidth: Theme.controlSm
                        enabled: selectedEntry.ownerAvailable
                        plain: true
                        text: "本批结果"
                        onClicked: root.openSelectedRecognition(root.entryQueueView.queueId, selectedEntryResult)
                    }
                }
            }
            ActionButton {
                objectName: "generateTimelineCaptions"
                visible: studio.panel === "字幕"
                Layout.fillWidth: true
                readonly property var task: studio.transcriptionTasks["@timeline"] || ({})
                readonly property bool running: task.state === "running"
                text: running ? task.message + "  取消" : "一键生成字幕"
                hint: running ? "取消本次识别" : "识别整条时间线中的视频原声和口播"
                enabled: running || (!studio.busy && !Object.values(studio.transcriptionTasks).some(t => t.state === "running"))
                onClicked: running ? studio.cancelCaptions("@timeline") : studio.generateTimelineCaptions()
            }
            RowLayout {
                visible: studio.panel === "素材"
                Layout.fillWidth: true
                spacing: 3
                Repeater {
                    model: [["all", "全部"], ["image", "图片"], ["video", "视频"], ["audio", "音频"]]
                    ActionButton {
                        required property var modelData
                        objectName: "assetCategory-" + modelData[0]
                        text: modelData[1]
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: Theme.controlSm
                        active: studio.assetCategory === modelData[0]
                        plain: !active
                        onClicked: studio.assetCategory = modelData[0]
                    }
                }
            }
            LabelText {
                visible: studio.panel === "音频" && !root.audioLibraryVisible
                text: "已导入音频 · " + bin.count
                font.pixelSize: 11
                color: Theme.secondary
            }
            ImportFeedback {
                visible: (studio.panel === "素材" || (studio.panel === "音频" && !root.audioLibraryVisible)) && rows.length > 0
                Layout.fillWidth: true
                projectId: studio.project.id || ""
                onLocate: assetId => {
                    studio.panel = "素材"
                    studio.assetCategory = "all"
                    term.clear()
                    Qt.callLater(() => {
                        const index = bin.filteredIds.indexOf(assetId)
                        if (index < 0) return
                        bin.positionViewAtIndex(index, GridView.Contain)
                        Qt.callLater(() => importFlight.startFrom(null, bin.itemAtIndex(index), "", ""))
                    })
                }
            }
            GridView {
                id: bin
                objectName: "assetBin"
                visible: !root.transitionBin && !root.audioLibraryVisible && !["字幕", "贴纸"].includes(studio.panel)
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                cellWidth: Math.max(90, width / 2)
                cellHeight: 105
                reuseItems: true
                cacheBuffer: cellHeight * 2
                onMovementStarted: root.clearSourceSkim()
                onVisibleChanged: if (!visible) root.clearSourceSkim()
                readonly property var filteredIds: {
                    if (!visible) return []
                    const revision = studio.assetCatalogRevision
                    return studio.matchingAssetIds(term.text.trim(), studio.panel === "音频" ? "audio" : studio.assetCategory)
                }
                model: ListModel { id: assetCards }
                onFilteredIdsChanged: {
                    const remaining = root.binSelection.filter(id => filteredIds.includes(id))
                    if (remaining.length !== root.binSelection.length) {
                        root.binSelection = remaining
                        if (!remaining.includes(root.binSelectionAnchor))
                            root.binSelectionAnchor = remaining[remaining.length - 1] || ""
                    }
                    if (visible) syncAssetKeys()
                }
                function syncAssetKeys() {
                    let first = 0
                    while (first < filteredIds.length && first < assetCards.count &&
                           filteredIds[first] === assetCards.get(first).assetKey) ++first
                    if (first === assetCards.count) {
                        for (let i = first; i < filteredIds.length; ++i)
                            assetCards.append({assetKey: filteredIds[i]})
                        return
                    }
                    const wanted = new Set(filteredIds.slice(first))
                    const existing = new Set()
                    for (let i = assetCards.count - 1; i >= first; --i) {
                        const id = assetCards.get(i).assetKey
                        if (wanted.has(id)) existing.add(id)
                        else assetCards.remove(i)
                    }
                    for (let i = first; i < filteredIds.length; ++i) {
                        const id = filteredIds[i]
                        if (!existing.has(id)) {
                            assetCards.insert(i, {assetKey: id})
                        } else if (assetCards.get(i).assetKey !== id) {
                            let old = i + 1
                            while (assetCards.get(old).assetKey !== id) ++old
                            assetCards.move(old, i, 1)
                        }
                    }
                }
                delegate: Item {
                    required property string assetKey
                    property bool pooled: false
                    readonly property var modelData: bin.visible && !pooled ? root.host.assetFor(assetKey) : ({})
                    id: tile
                    objectName: "assetTile-" + assetKey
                    property string skimmedId: ""
                    GridView.onPooled: {
                        pooled = true
                        if (skimmedId) root.clearSourceSkim(skimmedId)
                        skimmedId = ""
                        menuLoader.active = false
                    }
                    GridView.onReused: pooled = false
                    readonly property int encoded: modelData.proxyState === "encoding" && studio.proxyEncoding.source === modelData.path ? studio.proxyEncoding.percent : -1
                    readonly property bool chosen: root.binSelection.includes(assetKey)
                    readonly property string proxyLabel: encoded >= 0 ? "代理生成 " + encoded + "%" : ({"deferred":"按需生成代理", "queued":"代理排队中", "encoding":"代理生成中", "ready":"代理就绪", "failed":"代理失败"})[modelData.proxyState] || ""
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name || ""
                    width: bin.cellWidth - 6
                    height: 102
                    Rectangle {
                        width: parent.width
                        height: 63
                        radius: 5
                        color: Theme.inset
                        clip: true
                        ThemedIcon {
                            color: Theme.muted
                            anchors.centerIn: parent
                            width: 22
                            height: 22
                            visible: modelData.kind !== "audio" || !(modelData.waveform || []).length
                            source: modelData.kind === "audio" ? "icons/editWave.svg" : "icons/editFilm.svg"
                        }
                        Image {
                            anchors.fill: parent
                            source: modelData.thumbnail || ""
                            asynchronous: true
                            sourceSize.width: 320
                            sourceSize.height: 180
                            fillMode: Image.PreserveAspectCrop
                        }
                        Loader {
                            anchors.fill: parent
                            anchors.margins: 6
                            active: modelData.kind === "audio" && (modelData.waveform || []).length > 0
                            sourceComponent: Waveform { peaks: modelData.waveform || [] }
                        }
                        Rectangle {
                            visible: root.skimAsset.id === modelData.id
                            width: 2
                            height: parent.height
                            x: visible ? Math.min(parent.width - width, parent.width * root.skimPosition / Math.max(1, modelData.durationMs - 1)) : 0
                            color: Theme.focus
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
                        text: modelData.name || ""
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
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 63
                        radius: 5
                        color: "transparent"
                        border.color: Theme.focus
                        border.width: 2
                        visible: tile.chosen || root.pinnedAsset.id === modelData.id ||
                            (root.highlightedAsset === modelData.id && studio.busy)
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        id: tileMouse
                        ToolTip.visible: containsMouse && !pressed
                        ToolTip.delay: 600
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool playable: ["video", "audio", "image"].includes(modelData.kind)
                        property bool placeable: playable || ["subtitle", "text"].includes(modelData.kind)
                        property bool choosingMultiple: false
                        drag.target: placeable && !choosingMultiple && pressedButtons === Qt.LeftButton ? assetDrag : null
                        drag.smoothed: false
                        ToolTip.text: modelData.kind === "video" ? "点击预览，左右移鼠标查看源片，双击加入时间线"
                            : playable ? "点击预览，双击或拖到时间线" : "双击显示文件"
                        onPositionChanged: mouse => {
                            if (!assetKey || pressed || mouse.y > 63) {
                                if (tile.skimmedId) root.clearSourceSkim(tile.skimmedId)
                                tile.skimmedId = ""
                                return
                            }
                            tile.skimmedId = assetKey
                            root.skimSource(modelData, mouse.x / Math.max(1, width))
                        }
                        onExited: {
                            if (tile.skimmedId) root.clearSourceSkim(tile.skimmedId)
                            tile.skimmedId = ""
                        }
                        function openMenu() {
                            if (!tile.chosen) root.selectBinAsset(assetKey, Qt.NoModifier)
                            menuLoader.active = true
                            if (menuLoader.item) menuLoader.item.popup()
                        }
                        function moveDrag(x, y) {
                            const point = mapToItem(root, x, y)
                            assetDrag.x = point.x
                            assetDrag.y = point.y
                        }
                        onPressed: mouse => {
                            choosingMultiple = !!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))
                            if (mouse.button === Qt.LeftButton && placeable) {
                                assetDrag.draggedAssetId = modelData.id
                                assetDrag.draggedAssetTrack = ["subtitle", "text"].includes(modelData.kind) ? "subtitle"
                                    : modelData.kind === "audio" ? "audio" : "video"
                                assetDrag.draggedStickerId = ""
                                assetDrag.draggedTransitionId = ""
                                assetDrag.assetName = modelData.name
                                moveDrag(mouse.x, mouse.y)
                            }
                        }
                        drag.onActiveChanged: {
                            if (drag.active && !root.interactionLocked) {
                                root.clearSourceSkim()
                                assetDrag.Drag.start(Qt.CopyAction)
                            }
                        }
                        onReleased: mouse => {
                            if (assetDrag.Drag.active) {
                                moveDrag(mouse.x, mouse.y)
                                assetDrag.Drag.drop()
                            }
                        }
                        onCanceled: if (assetDrag.Drag.active) assetDrag.Drag.cancel()
                        onClicked: mouse => {
                            if (mouse.button === Qt.RightButton) openMenu()
                            else {
                                root.selectBinAsset(assetKey, mouse.modifiers)
                                if (choosingMultiple) root.clearSourcePreview()
                                else if (playable) root.pinSource(modelData)
                            }
                        }
                        onPressAndHold: openMenu()
                        onDoubleClicked: mouse => {
                            if (mouse.button !== Qt.LeftButton || choosingMultiple)
                                return
                            if (playable) {
                                root.clearSourcePreview()
                                studio.perform("addClip", {assetId: modelData.id})
                            } else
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
                        implicitHeight: Theme.controlSm
                        onClicked: studio.retryProxy(modelData.id)
                    }
                    Loader {
                        id: menuLoader
                        active: false
                        sourceComponent: AntMenu {
                            objectName: studio.normalRoleUiEnabled === true ? "binAssetContext-" + modelData.id : ""
                            normalRolePopupOwner: normalEditorMenus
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
                                text: "重新识别素材内容"
                                visible: ["video", "image"].includes(modelData.kind)
                                enabled: !studio.busy
                                onTriggered: studio.reidentifyAsset(modelData.id)
                            }
                            AntMenuItem {
                                text: "重新关联原片…"
                                onTriggered: root.host.relink(modelData.id)
                            }
                            AntMenuItem {
                                text: "复制音频署名"
                                visible: !!modelData.audioLibrary
                                onTriggered: studio.copyLibraryAudioCredit(modelData.audioLibrary.id)
                            }
                            AntMenuItem {
                                text: "显示文件位置"
                                onTriggered: studio.showFile(modelData.path)
                            }
                            AntMenuItem {
                                text: "从素材库移除"
                                enabled: root.canDeleteBinSelection && !studio.busy
                                onTriggered: root.deleteBinSelection()
                            }
                        }
                    }
                }
                Column {
                    anchors.centerIn: parent
                    visible: bin.count === 0
                    spacing: 9
                    LabelText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: term.text ? "没有匹配素材"
                            : studio.panel === "音频" || studio.assetCategory === "audio" ? "还没有导入音频"
                            : studio.assetCategory === "image" ? "还没有导入图片"
                            : studio.assetCategory === "video" ? "还没有导入视频" : "暂无素材"
                        color: Theme.secondary
                    }
                    ActionButton {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: !term.text
                        glyph: "editPlus1"
                        text: "导入素材"
                        onClicked: root.host.pick(false, true)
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
            Item {
                visible: studio.panel === "字幕"
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
    Panel {
        id: playerPane
        objectName: "playerPane"
        readonly property string sourceAssetId: root.sourceAsset.id || ""
        readonly property real sourcePositionMs: root.skimAsset.id ? root.skimPosition : root.sourcePlayer.positionMs
        readonly property var controlPlayer: root.showSource ? root.sourcePlayer : media
        readonly property bool compactControls: width < Theme.playerCompactWidth
        EditorHover { enabled: root.readOnlyPreview }
        TapHandler {
            onTapped: if (!root.interactionLocked || root.readOnlyPreview) playerPane.forceActiveFocus(Qt.MouseFocusReason)
        }
        parent: root.compactWorkbench ? playerDock : root.workspaceLayout === "portraitLeft" ? leftDock : root.workspaceLayout === "portraitRight" ? rightDock : playerDock
        anchors.fill: parent
        visible: !root.playerFocused
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            GridLayout {
                columns: playerPane.compactControls ? 3 : 4
                columnSpacing: 4
                rowSpacing: 4
                Layout.fillWidth: true
                Layout.margins: 8
                LabelText {
                    Layout.fillWidth: true
                    Layout.columnSpan: playerPane.compactControls ? 3 : 1
                    Layout.minimumWidth: 0
                    text: root.showSource ? "素材预览 · " + root.sourceAsset.name
                        : media.durationMs > 0 ? "播放器 · " + studio.project.fps + " fps" : "播放器"
                    font.weight: Font.DemiBold
                }
                ActionButton {
                    objectName: "returnToTimelinePreview"
                    visible: !!root.pinnedAsset.id
                    text: "返回时间线"
                    plain: true
                    implicitHeight: Theme.controlSm
                    onClicked: root.clearSourcePreview()
                }
                ActionButton {
                    objectName: "douyinPreviewAction"
                    visible: !root.showSource
                    text: "抖音预览"
                    plain: true
                    implicitHeight: Theme.controlSm
                    enabled: !media.preparingTimeline && media.durationMs > 0
                    hoverEnabled: !root.interactionLocked
                    opacity: root.interactionLocked ? .42 : enabled ? 1 : .42
                    onClicked: {
                        if (root.interactionLocked) root.host.showNotice("AI 正在操作", "info", 1300)
                        else douyinPreview.open()
                    }
                }
                AntComboBox {
                    objectName: "previewQuality"
                    normalRolePopupOwner: normalEditorMenus
                    visible: !root.showSource
                    Accessible.name: "预览画质"
                    implicitWidth: playerPane.compactControls ? 80 : 112
                    implicitHeight: Theme.controlSm
                    enabled: !root.interactionLocked
                    textRole: "label"
                    model: [{id: "480", label: "480p"}, {id: "720", label: "720p"}, {id: "original", label: "原始画质"}]
                    currentIndex: Math.max(0, model.findIndex(choice => choice.id === studio.previewQuality))
                    onActivated: index => studio.previewQuality = model[index].id
                    ToolTip.visible: hovered
                    ToolTip.text: "预览画质"
                }
                ActionButton {
                    id: fullscreenButton
                    objectName: "playerFullscreen"
                    visible: !root.showSource
                    hint: "全屏播放（双击画面进入或退出）"
                    enabled: !media.preparingTimeline && media.durationMs > 0
                    hoverEnabled: !root.interactionLocked
                    opacity: root.interactionLocked ? .42 : enabled ? 1 : .42
                    glyph: "editFit"
                    plain: true
                    implicitHeight: Theme.controlSm
                    onClicked: root.togglePlayerFocus()
                }
            }
            Rectangle {
                objectName: "playerPreviewCanvas"
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.inset
                PreviewSurface {
                    anchors.fill: parent
                    engine: visible ? media : null
                    visible: !root.showSource && (!media.preparingTimeline || media.hasPreviewFrame)
                             && media.durationMs > 0 && !douyinPreview.visible
                }
                Image {
                    anchors.fill: parent
                    visible: root.showSource && (sourceFrame.visible ? sourceFrame.decodedPositionMs < 0 : !root.sourcePlayer.hasPreviewFrame)
                    source: visible ? root.sourceAsset.thumbnail || "" : ""
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
                SourceFrame {
                    id: sourceFrame
                    objectName: "assetSkimFrame"
                    anchors.fill: parent
                    visible: !!root.skimAsset.id || root.pinnedAsset.kind === "image"
                }
                PreviewSurface {
                    anchors.fill: parent
                    visible: !!root.pinnedAsset.id && !root.skimAsset.id && root.pinnedAsset.kind === "video"
                    engine: visible ? root.sourcePlayer : null
                }
                ThemedIcon {
                    anchors.centerIn: parent
                    width: 42; height: 42
                    visible: root.showSource && root.sourceAsset.kind === "audio"
                    color: Theme.secondary
                    source: "icons/editWave.svg"
                }
                // Behind sticker handles, outside the transport and source preview.
                MouseArea {
                    anchors.fill: parent
                    enabled: fullscreenButton.visible && fullscreenButton.enabled
                    acceptedButtons: Qt.LeftButton
                    onDoubleClicked: root.togglePlayerFocus()
                }
                StickerOverlay {
                    objectName: "stickerCanvasOverlay"
                    anchors.centerIn: parent
                    readonly property real aspect: (studio.project.width || 16) / (studio.project.height || 9)
                    width: Math.min(parent.width, parent.height * aspect)
                    height: width / aspect
                    sticker: timeline.selected.track === "sticker" ? timeline.selected : ({})
                    readonly property bool canAdjust: !root.showSource && !!sticker.id && !sticker.disabled &&
                                                      !media.playing && !root.interactionLocked
                    positionMs: canAdjust ? media.positionMs : -1
                    visible: canAdjust && positionMs >= sticker.startMs && positionMs < sticker.startMs + sticker.durationMs
                }
                LabelText {
                    anchors.centerIn: parent
                    visible: !root.showSource && (!media.durationMs || (media.preparingTimeline && !media.hasPreviewFrame))
                    text: media.preparingTimeline ? "正在准备预览…" : "暂无预览"
                    color: Theme.secondary
                }
            }
            AntSlider {
                objectName: "previewProgress"
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                enabled: !root.skimAsset.id && playerPane.controlPlayer.durationMs > 0
                from: 0
                to: Math.max(1, root.skimAsset.id ? root.skimAsset.durationMs : playerPane.controlPlayer.durationMs)
                value: root.showSource ? playerPane.sourcePositionMs : media.positionMs
                onPressedChanged: pressed ? playerPane.controlPlayer.beginScrub() : playerPane.controlPlayer.endScrub()
                onMoved: playerPane.controlPlayer.scrubTo(value)
                implicitHeight: Theme.controlSm
            }
            GridLayout {
                columns: playerPane.compactControls ? 3 : 4
                columnSpacing: 4
                rowSpacing: 4
                Layout.fillWidth: true
                Layout.margins: 4
                LabelText {
                    Layout.columnSpan: playerPane.compactControls ? 3 : 1
                    Layout.minimumWidth: playerPane.compactControls ? Math.max(0, playerPane.width - 8) : 0
                    horizontalAlignment: playerPane.compactControls ? Text.AlignHCenter : Text.AlignLeft
                    objectName: "previewTimecode"
                    readonly property string totalTime: root.timecode(root.showSource ? root.sourceAsset.durationMs || 0 : media.durationMs)
                    readonly property bool tracked: !root.showSource && PreviewTime.pausedTimeline(media)
                    readonly property real frameMs: tracked ? PreviewTime.pausedPosition(media) : -1
                    readonly property bool awaitingFrame: tracked && PreviewTime.awaiting(media, frameMs)
                    readonly property real ordinaryTime: root.showSource ? playerPane.sourcePositionMs :
                        media.hoverPositionMs >= 0 ? media.hoverPositionMs : media.positionMs
                    readonly property string shownTime: !tracked ? root.timecode(ordinaryTime) :
                        frameMs >= 0 ? root.timecode(frameMs) : "--:--:--:--"
                    text: PreviewTime.presentation(shownTime, totalTime, awaitingFrame)
                    color: awaitingFrame ? Theme.secondary : Theme.text
                    font.pixelSize: Qt.platform.os === "windows" ? 12 : 10
                    Layout.fillWidth: true
                }
                ActionButton {
                    objectName: "previewPrevFrame"
                    Layout.alignment: Qt.AlignHCenter
                    glyph: "editPrev"
                    plain: true
                    hint: "上一帧"
                    enabled: !root.skimAsset.id && playerPane.controlPlayer.durationMs > 0
                    onClicked: playerPane.controlPlayer.seek(Math.max(0, playerPane.controlPlayer.positionMs - 1000 / ((root.showSource ? root.sourceAsset.fps : studio.project.fps) || 25)))
                }
                ActionButton {
                    objectName: "previewPlayPause"
                    Layout.alignment: Qt.AlignHCenter
                    glyph: playerPane.controlPlayer.playing ? "" : "editPlay"
                    text: playerPane.controlPlayer.playing ? "Ⅱ" : ""
                    primary: true
                    enabled: !root.skimAsset.id && playerPane.controlPlayer.durationMs > 0
                    hint: "播放或暂停"
                    onClicked: playerPane.controlPlayer.playPause()
                }
                ActionButton {
                    objectName: "previewNextFrame"
                    Layout.alignment: Qt.AlignHCenter
                    glyph: "editNext"
                    plain: true
                    hint: "下一帧"
                    enabled: !root.skimAsset.id && playerPane.controlPlayer.durationMs > 0
                    onClicked: playerPane.controlPlayer.seek(playerPane.controlPlayer.positionMs + 1000 / ((root.showSource ? root.sourceAsset.fps : studio.project.fps) || 25))
                }
            }
        }
    }
    ClipInspector {
        id: inspector
        normalRolePopupOwner: normalEditorMenus
        objectName: "inspectorPane"
        parent: root.compactWorkbench ? compactToolHost : root.workspaceLayout === "inspector" ? rightDock : inspectorDock
        visible: !root.compactWorkbench || root.compactPanel === "inspector"
        anchors.fill: parent
        host: root.host
        clip: timeline.selected
        selectedCut: timeline.selectedCut
        canDetachAudio: timeline.canDetach
        canSeparateStems: timeline.canSeparate && !timeline.selected.audioStem
        onSeparateStems: keep => timeline.requestStem(keep)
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
        normalRolePopupOwner: normalEditorMenus
        onSelectionUsed: root.clearBinSelection()
        objectName: "timelinePane"
        parent: timelineDock
        anchors.fill: parent
        host: root.host
        TapHandler {
            enabled: root.showSource
            onPressedChanged: if (pressed) root.clearSourcePreview()
        }
        onStickerDropped: (templateId, at, placement) => root.insertSticker(templateId, at, placement)
        onEditTransition: { root.showToolPane("inspector"); inspector.tab = "转场" }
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
        jobs: studio.activeJobsView
        entryRecognitionView: root.entryQueueView
        previewReadable: !media.preparingTimeline && media.durationMs > 0 && !media.exporting
        editSurfaces: [mediaPanel, inspector, timeline]
        onBlockedInteraction: {
            if (root.assistantFocused) studio.reportEditorFocusTransfer(false, true)
            root.host.showNotice("AI 正在操作", "info", 1300)
        }
        onSourceRecognitionRequested: sourceRecognition.open()
        onEntryRecognitionRequested: (key, control) => root.openSelectedRecognition(key, control)
    }
    SelectedRecognitionEntry {
        id: selectedEntry
        ownerAvailable: root.visible && root.host.editing && studio.sourceRecognitionUiEnabled === false &&
            !root.normalRoleOwnedOverlay && !sourceRecognition.visible && !sourceRecognition.popupCycleActive &&
            !sourceRecognition.normalCycle && !douyinPreview.visible && !canvasDialog.visible && !trim.visible &&
            !proposalPreview.visible && !shield.interruptConfirmation.visible &&
            !assistantPane.normalRoleLocalOverlay && !assistantPane.normalReviewCycleActive && !assistantPane.ordinaryDraftModalOpen
        materialAvailable: mediaPanel.visible && importTools.showSelection
        pickerAvailable: materialAvailable && !root.interactionLocked && !studio.busy
        queueView: root.entryQueueView
        onFinishedEntry: (project, settings) => {
            const control = root.entryReturnFocus
            root.entryReturnFocus = null
            if (project !== studio.projectId || !selectedEntry.ownerAvailable || root.modalOpen) return
            if (settings) {
                if (selectedEntry.materialAvailable) root.host.showManager("模型连接")
                return
            }
            const focusAtClose = root.host.activeFocusItem
            Qt.callLater(() => {
                if (project !== studio.projectId || !selectedEntry.ownerAvailable || root.modalOpen ||
                        root.host.activeFocusItem !== focusAtClose) return
                if (control?.visible && control.enabled) control.forceActiveFocus(Qt.PopupFocusReason)
                else if (selectedEntryOpen.visible && selectedEntryOpen.enabled)
                    selectedEntryOpen.forceActiveFocus(Qt.PopupFocusReason)
                else if (mediaPanel.visible) mediaPanel.forceActiveFocus(Qt.PopupFocusReason)
            })
        }
    }
    SourceRecognitionDialog {
        id: sourceRecognition
        normalOwnerAvailable: root.visible && root.assistantVisible && root.host.editing &&
            !root.normalRoleOwnedOverlay && !assistantPane.normalRoleLocalOverlay
        onNormalRoleClosed: scope => root.restoreNormalRoleDraftFocus(scope)
        onOrdinaryDraftRequested: {
            if (!root.assistantVisible) root.toggleAssistant()
            else Qt.callLater(() => assistantPane.focusDraft())
        }
    }
    Connections {
        target: studio
        function onSourceComposeRecognitionRequested() { sourceRecognition.open() }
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

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0
import QtCore

Panel {
    id: root
    required property var host
    property var normalRolePopupOwner: null
    signal stickerDropped(string templateId, real at, var placement)
    signal editTransition()
    signal selectionUsed()
    property bool interactionLocked: false
    TapHandler {
        onTapped: if (!root.interactionLocked) root.forceActiveFocus(Qt.MouseFocusReason)
    }
    property string selection: studio.selectedClipId || ""
    onSelectionChanged: if (studio.selectedClipId !== selection)
        studio.selectedClipId = selection
    Connections {
        target: studio
        function onSelectionChanged() {
            if (studio.selectedClipId) root.focusedCut = null
            if (root.selection !== studio.selectedClipId)
                root.selection = studio.selectedClipId
        }
    }
    readonly property var clipLayout: {
        const byId = new Map(), tracks = new Map()
        let duration = 0
        for (const clip of studio.timelineClips) {
            byId.set(clip.id, clip)
            duration = Math.max(duration, clip.startMs + clip.durationMs)
            let lanes = tracks.get(clip.track)
            if (!lanes) { lanes = new Map(); tracks.set(clip.track, lanes) }
            const lane = clip.videoLane || ""
            if (!lanes.has(lane)) lanes.set(lane, [])
            lanes.get(lane).push(clip)
        }
        return {byId, tracks, duration}
    }
    property var selected: clipLayout.byId.get(selection) || ({})
    readonly property var selectedIds: studio.selectedClipIds
    readonly property var selectedIdSet: new Set(Array.from(selectedIds))
    readonly property var transitionCuts: studio.transitionCuts
    readonly property var markedCuts: transitionCuts.filter(c => !!c.transitionId)
    property var focusedCut: null
    readonly property var selectedCut: focusedCut && focusedCut.projectId === studio.project.id
        ? markedCuts.find(c => c.rightClipId === focusedCut.rightClipId && c.leftClipId === focusedCut.leftClipId) || null : null
    function selectCut(cut) {
        selectOne("")
        focusedCut = {projectId: studio.project.id, rightClipId: cut.rightClipId, leftClipId: cut.leftClipId}
        media.seek(cut.atMs)
        forceActiveFocus(Qt.MouseFocusReason)
    }
    property string selectionAnchor: ""
    readonly property string selectModifier: Qt.platform.os === "osx" ? "⌘" : "Ctrl"
    function selectOne(id) {
        selectionUsed()
        focusedCut = null
        studio.setClipSelection(id ? [id] : [], id)
        selectionAnchor = id
    }
    function toggleClip(id) {
        const ids = Array.from(selectedIds)
        const index = ids.indexOf(id)
        if (index >= 0) ids.splice(index, 1)
        else ids.push(id)
        studio.setClipSelection(ids, index < 0 ? id : selection)
        selectionAnchor = studio.selectedClipId
    }
    function extendTo(target) {
        const clips = studio.project.clips || []
        const anchorId = selectedIds.includes(selectionAnchor) ? selectionAnchor : selection
        const anchor = clips.find(c => c.id === anchorId)
        if (!anchor) { selectOne(target.id); return }
        const from = laneIndex(anchor.track, anchor.videoLane), to = laneIndex(target.track, target.videoLane)
        const left = Math.min(anchor.startMs, target.startMs), right = Math.max(anchor.startMs, target.startMs)
        const ids = Array.from(selectedIds)
        const known = new Set(ids)
        for (const clip of clips) {
            const row = laneIndex(clip.track, clip.videoLane)
            if (row >= Math.min(from, to) && row <= Math.max(from, to) &&
                clip.startMs >= left && clip.startMs <= right && !known.has(clip.id)) ids.push(clip.id)
        }
        studio.setClipSelection(ids, target.id)
        selectionAnchor = anchor.id
    }
    function selectAllClips() {
        const ids = (studio.project.clips || []).map(c => c.id)
        studio.setClipSelection(ids, selection || ids[0] || "")
        selectionAnchor = studio.selectedClipId
    }
    function initialZoom() {
        const count = clipLayout.byId.size
        return count > 160 ? Math.min(32, Math.ceil(count / 40)) : 1
    }
    property real zoom: initialZoom()
    property bool blade: false
    property alias magnetic: preferences.magnetic
    property alias snapping: preferences.snapping
    Settings {
        id: preferences
        category: "Timeline"
        property bool magnetic: true
        property bool snapping: true
    }
    property real rulerWidth: Math.max(200, trackScroll.width) * zoom
    property real span: {
        const duration = media.preparingTimeline || !media.durationMs ? clipLayout.duration : media.durationMs
        if (!duration)
            return 30000
        const rawStep = Math.max(100, duration / 6)
        const unit = Math.pow(10, Math.floor(Math.log10(rawStep)))
        const niceStep = ([1, 2, 5, 10].find(value => value * unit >= rawStep) || 10) * unit
        return niceStep * 6
    }
    property real scale: rulerWidth / span
    readonly property real hoverTimeMs: previewHover.hovered && !previewPress.active && !timelinePinch.active
        && !interactionLocked && !studio.editBlocked && !media.preparingTimeline && media.durationMs > 0
        ? Math.min(timeAt(previewHover.point.position.x), Math.max(0, media.durationMs - 2)) : -1
    readonly property real previewTimeMs: media.playing ? -1 : hoverTimeMs
    property bool ownsHoverFrame: false
    onPreviewTimeMsChanged: {
        if (previewTimeMs >= 0 && !media.scrubbing) {
            ownsHoverFrame = true
            media.hoverPreview(previewTimeMs)
        } else if (ownsHoverFrame) {
            ownsHoverFrame = false
            if (!media.scrubbing) media.clearHoverPreview()
        }
    }
    Component.onDestruction: if (ownsHoverFrame && media) media.clearHoverPreview()

    function resetProjectView() {
        zoomMotion.stop()
        zoom = initialZoom()
        blade = false
        selectionAnchor = ""
        focusedCut = null
        rangeFrom = -1
        rangeTo = -1
        trackScroll.cancelFlick()
        trackScroll.contentX = 0
        trackScroll.contentY = 0
        if (rangeMenu.visible) rangeMenu.close()
        if (clipMenu.visible) clipMenu.close()
    }

    function timeAt(viewportX) {
        return Math.max(0, Math.round((viewportX + trackScroll.contentX) / scale))
    }
    function playAtPointer() {
        if (media.durationMs <= 0) return
        if (!media.playing && hoverTimeMs >= 0) media.seek(hoverTimeMs)
        media.playPause()
    }
    readonly property real tickMs: {
        const minimumMs = 85 / scale
        if (minimumMs < 1000) {
            const fps = Math.max(1, Number(studio.project.fps) || 30)
            const shortSteps = [1, 2, 5, 10, Math.round(fps / 2)]
                .map(frames => frames * 1000 / fps).filter(ms => ms < 1000)
                .sort((a, b) => a - b)
            return shortSteps.find(ms => ms >= minimumMs) || 1000
        }
        const unit = Math.pow(10, Math.floor(Math.log10(minimumMs)))
        return ([1, 2, 5, 10].find(n => n * unit >= minimumMs) || 10) * unit
    }
    readonly property var trackKinds: [["subtitle", "字幕"], ["sticker", "贴纸"], ["video", "视频"],
                                       ["audio", "原声"], ["voice", "配音"]]
    readonly property real laneHeight: lanes.count === 1 ? Math.max(Theme.controlSm, trackScroll.height - 24)
        : Math.max(Theme.controlSm, Math.min(62, (trackScroll.height - 24) / Math.max(1, lanes.count)))
    property real trackMoveY: -1
    property real rangeFrom: -1
    property real rangeTo: -1
    property var contextRange: ({})
    readonly property alias exportRangeMenu: rangeMenu
    readonly property var workRange: studio.project.workRange || ({})
    readonly property bool hasWorkRange: workRange.inMs !== undefined || workRange.outMs !== undefined
    readonly property var shownRange: rangeFrom >= 0
        ? ({inMs: Math.min(rangeFrom, rangeTo), outMs: Math.max(rangeFrom, rangeTo)}) : workRange
    ListModel { id: lanes }
    function updateLanes() {
        const rows = []
        for (const [track, title] of trackKinds) {
            const matching = clipLayout.tracks.get(track)
            if (!matching) continue
            const ids = Array.from(matching.keys())
            ids.sort((a, b) => (matching.get(a)[0].videoLaneOrder || 0) -
                               (matching.get(b)[0].videoLaneOrder || 0))
            if (!["audio", "voice"].includes(track)) ids.reverse()
            const libraryLanes = {music: 0, effect: 0}
            ids.forEach((id, i) => {
                const members = matching.get(id)
                const kind = members[0].libraryAudioKind
                let name = ids.length <= 1 ? title : track === "video" && !id ? "主视频" : title + " " + (i + 1)
                if (track === "audio" && (kind === "music" || kind === "effect") &&
                    members.every(c => c.libraryAudioKind === kind)) {
                    const index = ++libraryLanes[kind]
                    name = (kind === "music" ? "音乐" : "音效") + (index > 1 ? " " + index : "")
                }
                rows.push({key: track + "/" + id, trackType: track, laneId: id, title: name,
                           shown: members.some(c => !c.disabled)})
            })
        }
        for (let i = lanes.count - 1; i >= 0; --i)
            if (!rows.some(row => row.key === lanes.get(i).key)) lanes.remove(i)
        rows.forEach((row, i) => {
            let current = -1
            for (let j = i; j < lanes.count; ++j)
                if (lanes.get(j).key === row.key) { current = j; break }
            if (current < 0) lanes.insert(i, row)
            else {
                if (current !== i) lanes.move(current, i, 1)
                lanes.set(i, row)
            }
        })
        if (laneColumn) laneColumn.forceLayout()
    }
    function dropPlacement(track, viewportY) {
        if (!track || laneIndex(track) < 0) return {}
        const y = viewportY + trackScroll.contentY - 24
        const index = Math.floor(y / root.laneHeight)
        const row = index >= 0 && index < lanes.count ? lanes.get(index) : null
        if (row?.trackType !== track) return {newTrack: true}
        const offset = y - index * root.laneHeight
        return offset <= 8 || offset >= root.laneHeight - 8 ? {newTrack: true} : {videoLane: row.laneId}
    }
    function assetDropPlacement(viewportY, track) {
        const placements = {}
        if (track) placements[track] = dropPlacement(track, viewportY)
        else {
            const index = Math.floor((viewportY + trackScroll.contentY - 24) / root.laneHeight)
            const row = index >= 0 && index < lanes.count ? lanes.get(index) : null
            if (row) placements[row.trackType] = dropPlacement(row.trackType, viewportY)
            else if (viewportY < 24) placements.video = dropPlacement("video", viewportY)
            else placements.audio = dropPlacement("audio", viewportY)
        }
        return {placements: placements, magnetic: root.magnetic}
    }
    function previewRange(viewportX) {
        return Math.min(media.durationMs, root.timeAt(viewportX))
    }
    function startRange(viewportX) {
        if (root.interactionLocked || studio.editBlocked || media.durationMs <= 0) return
        rangeFrom = previewRange(viewportX)
        rangeTo = rangeFrom
    }
    function updateRange(viewportX) {
        if (rangeFrom >= 0) rangeTo = previewRange(viewportX)
    }
    function endRange() {
        const hasDrag = rangeFrom >= 0 && Math.abs(rangeTo - rangeFrom) * root.scale > 3
        const range = shownRange
        rangeFrom = -1
        if (hasDrag) studio.perform("setWorkRange", range)
        return hasDrag
    }
    function showsRangeAt(time) {
        return hasWorkRange && time >= (workRange.inMs || 0) && time <= (workRange.outMs ?? media.durationMs)
    }
    function showExportMenu(area, x, y) {
        if (!hasWorkRange || root.interactionLocked || studio.editBlocked) return
        contextRange = workRange
        const point = area.mapToItem(rangeMenu.parent, x, y)
        rangeMenu.popup(point.x, point.y)
    }
    function laneIndex(track, id) {
        let first = -1
        for (let i = 0; i < lanes.count; ++i) {
            const row = lanes.get(i)
            if (row.trackType !== track) continue
            if (first < 0) first = i
            if (row.laneId === (id || "")) return i
        }
        return id ? -1 : first
    }
    function toggleTrack(track, id, shown) {
        studio.perform("setTrackEnabled", {track: track, videoLane: id || "", enabled: !shown})
    }
    function toggleSelectedTrack() {
        const index = laneIndex(selected.track, selected.videoLane)
        if (index < 0) return
        const row = lanes.get(index)
        toggleTrack(row.trackType, row.laneId, row.shown)
    }
    onClipLayoutChanged: if (laneColumn) updateLanes()
    Component.onCompleted: updateLanes()
    readonly property var selectedAsset: selected.assetId ? host.assetFor(selected.assetId) : ({})
    readonly property bool canSeparate: !!selected.id && ["video", "audio", "voice"].includes(selected.track)
        && !selected.audioDetached && selectedAsset.kind !== "image" && selectedAsset.hasAudio !== false
    readonly property bool canRunStem: canSeparate && !selected.audioStem && !studio.busy
        && studio.stemTasks[selection]?.status !== "running"
    readonly property bool canDetach: canSeparate && selected.track === "video"
    readonly property bool hasCaptionSource: ["video", "audio", "voice"].includes(selected.track)
    readonly property var captionTasks: studio.transcriptionTasks || ({})
    readonly property string runningCaptionSource: Object.keys(captionTasks).find(key => captionTasks[key].state === "running") || ""
    readonly property bool canGenerateCaptions: hasCaptionSource && selectedAsset.kind !== "image" &&
        selectedAsset.hasAudio !== false && !selected.audioDetached && !selected.disabled && !studio.busy &&
        !runningCaptionSource
    property string captionTaskSource: ""
    readonly property var captionTask: {
        const clips = studio.project.clips || []
        const id = [root.runningCaptionSource, root.captionTaskSource, root.selection].find(key => key &&
            root.captionTasks[key] && clips.some(clip => clip.id === key))
        return id ? Object.assign({clipId: id}, root.captionTasks[id]) : ({})
    }
    onCaptionTaskChanged: if (captionTask.state === "succeeded") root.showResult(captionTask.message)
    property string lastSplitResult: ""
    property string lastSplitSource: ""
    property string lastSplitAsset: ""
    property string shownTask: ""
    readonly property var taskRow: {
        const tasks = studio.stemTasks || {}
        const clips = studio.project.clips || []
        const id = [root.shownTask, ...Object.keys(tasks)].find(k => k && clips.some(c => c.id === k)
            && tasks[k] && ["running", "failed", "cancelled"].includes(tasks[k].status))
        return id ? Object.assign({clipId:id}, tasks[id]) : ({})
    }
    function requestStem(keep) {
        installStem.keep = keep
        installStem.sourceClip = selection
        shownTask = selection
        if (Qt.platform.os === "windows" || studio.stemModelReady) studio.separateVocals(selection, keep)
        else installStem.open()
    }
    Connections {
        target: studio
        function onAudioSplitCommitted(projectId, source, result, label) {
            if (projectId !== studio.project.id) return
            const info = (studio.project.clips || []).find(c => c.id === result)
            if (!info) return
            root.lastSplitResult = result
            root.lastSplitSource = source
            root.lastSplitAsset = info.assetId
            const companion = label === "分离人声和背景声" ? (studio.project.clips || []).find(c =>
                c.id !== result && c.separatedFrom === source && c.audioStem === "backing") : null
            const companionId = companion?.id || ""
            root.showResult(companionId ? "人声已到配音轨 · 背景声已到原声轨" :
                            label + " · " + (info.track === "voice" ? "配音轨" : "原声轨"))
            const follow = root.selection === source && !studio.editBlocked
            Qt.callLater(function() {
                if (projectId !== studio.project.id || !(studio.project.clips || []).some(c => c.id === result)) return
                const target = root.clipItem(result)
                if (follow && root.selection === source) root.selection = result
                splitFlight.startFrom(root.clipItem(source), target, companionId ? "人声" : label, "editWave")
                if (companionId) backingFlight.startFrom(root.clipItem(source), root.clipItem(companionId), "背景声", "editWave")
                else backingFlight.stop()
            })
        }
        function onProjectChanged() {
            if (root.resultMatches && !root.resultMatches()) root.clearResult()
            if (root.lastSplitResult && !(studio.project.clips || []).some(c => c.id === root.lastSplitResult && c.separatedFrom === root.lastSplitSource && c.assetId === root.lastSplitAsset)) {
                root.lastSplitResult = ""
                root.clearResult()
                splitFlight.stop()
                backingFlight.stop()
            }
        }
    }
    ResultFlight { id: splitFlight }
    ResultFlight { id: backingFlight }
    AntMenu {
        id: rangeMenu
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "timelineRangeMenu"
        parent: Overlay.overlay
        popupType: Popup.Item
        AntMenuItem {
            objectName: "saveTimelineExportRange"
            text: "作为单个视频导出"
            onTriggered: studio.perform("addExportSegment", root.contextRange)
        }
        AntMenuItem {
            objectName: "exportTimelineRangeNow"
            text: "立即导出当前选区"
            onTriggered: studio.exportSelection(root.contextRange)
        }
        AntMenuItem {
            text: "清除选区"
            onTriggered: studio.perform("setWorkRange", {clear: true})
        }
    }
    AntMenu {
        id: clipMenu
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "timelineClipMenu"
        parent: Overlay.overlay
        implicitWidth: 205
        AntMenuItem { text: "分割"; enabled: root.canSplit(); onTriggered: root.split() }
        AntMenuItem { text: "复制"; onTriggered: studio.copyTimeline(false, false, false) }
        AntMenuItem { text: "删除"; enabled: root.selectedIds.length > 0; onTriggered: root.remove() }
        AntMenuItem {
            text: "作为单个视频导出"
            onTriggered: studio.perform("addExportSegment", {inMs: root.selected.startMs, outMs: root.selected.startMs + root.selected.durationMs})
        }
        AntMenuItem {
            text: "立即导出此片段"
            onTriggered: studio.exportSelection({inMs: root.selected.startMs, outMs: root.selected.startMs + root.selected.durationMs})
        }
        AntMenuItem {
            text: "编辑转场"
            visible: root.hasCaptionSource
            onTriggered: root.editTransition()
        }
        MenuSeparator { visible: root.hasCaptionSource }
        AntMenuItem {
            objectName: "generateCaptionsItem"
            text: "生成字幕"
            visible: root.hasCaptionSource
            enabled: root.canGenerateCaptions
            onTriggered: {
                root.captionTaskSource = root.selection
                studio.generateCaptions(root.selection)
            }
        }
        MenuSeparator { visible: root.canSeparate }
        AntMenuItem {
            objectName: "detachAudioItem"
            text: "分离音频"
            shortcutText: Qt.platform.os === "osx" ? "⌘⌥S" : "Ctrl+Alt+S"
            visible: root.canDetach
            enabled: !studio.editBlocked
            onTriggered: studio.perform("detachAudio", {clipId: root.selection})
        }
        MenuSeparator { visible: root.canDetach }
        AntMenuItem {
            objectName: "keepVocalsItem"
            visible: root.canSeparate
            enabled: root.canRunStem
            text: "仅保留人声"
            onTriggered: root.requestStem("vocals")
        }
        AntMenuItem {
            objectName: "keepBackingItem"
            visible: root.canSeparate
            enabled: root.canRunStem
            text: "仅保留背景声"
            onTriggered: root.requestStem("backing")
        }
        AntMenuItem {
            objectName: "splitVocalsItem"
            visible: root.canSeparate
            enabled: root.canRunStem
            text: "分离为人声和背景声两轨"
            onTriggered: root.requestStem("both")
        }
    }
    AntDialog {
        id: installStem
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: 355
        title: "下载人声分离模型"
        property string sourceClip: ""
        property string keep: "both"
        contentItem: ColumnLayout {
            LabelText { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "首次使用需下载约 87 MB。下载完成后，人声与背景声可在本机离线分离。" }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ActionButton { text: "取消"; onClicked: installStem.close() }
                ActionButton { text: "下载并分离"; primary: true; onClicked: {
                    installStem.close()
                    studio.separateVocals(installStem.sourceClip, installStem.keep)
                } }
            }
        }
    }
    function clipItem(id) {
        for (let i = 0; i < laneRows.count; ++i) {
            const block = laneRows.itemAt(i)?.blocks.get(id)
            if (block && !block.exiting) return block
        }
        return null
    }
    function revealEdit(track, at, operation, duration) {
        const lane = laneRows.itemAt(laneIndex(track))
        if (!lane) return
        const x = at * scale
        if (x < trackScroll.contentX || x > trackScroll.contentX + trackScroll.width - 16)
            trackScroll.contentX = Math.max(0, Math.min(rulerWidth - trackScroll.width, x - trackScroll.width / 3))
        lane.flashEdit(at, operation, duration)
    }
    function trackHeading(track) {
        const index = laneIndex(track)
        return index < 0 ? null : trackLabels.itemAt(index)
    }
    property var resultMatches: null
    property int resultNotice: 0
    readonly property string resultText: resultNotice && host.workspaceNotification.visible &&
        host.workspaceNotification.noticeId === resultNotice ? host.workspaceNotification.message : ""
    onResultTextChanged: if (!resultText) resultMatches = null
    function showResult(text, stillApplies = null) {
        resultNotice = host.showNotice(text)
        resultMatches = stillApplies
    }
    function clearResult() {
        if (resultNotice) host.dismissNotice(resultNotice)
        resultNotice = 0
        resultMatches = null
    }
    function canSplit() {
        return !!selected.id && media.positionMs > selected.startMs && media.positionMs < selected.startMs + selected.durationMs
    }
    function split() {
        let at = media.positionMs
        let target = selected.id ? selected : (studio.project.clips || []).find(c => c.track === "video" && at > c.startMs && at < c.startMs + c.durationMs)
        if (target && at > target.startMs && at < target.startMs + target.durationMs)
            studio.perform("split", {clipId: target.id, atMs: at})
    }
    function remove() {
        if (selectedCut)
            studio.perform("setTransition", {rightClipId: selectedCut.rightClipId, transitionId: "none"})
        else if (selectedIds.length === 1)
            studio.perform("remove", {
                clipId: selection, ripple: magnetic
            })
        else if (selectedIds.length > 1)
            studio.perform("removeClips", {clipIds: selectedIds, ripple: magnetic})
    }
    // Animate discrete buttons only. Pinch, wheel and slider follow the hand directly.
    NumberAnimation {
        id: zoomMotion
        target: root
        property: "zoom"
        duration: Theme.dialogMotionMs
        easing.type: Easing.OutCubic
        property real anchor
        property real time
    }
    onZoomChanged: if (zoomMotion.running) positionZoom()
    function positionZoom() {
        trackScroll.contentX = Math.max(0, Math.min(rulerWidth - trackScroll.width,
            zoomMotion.time * scale - zoomMotion.anchor))
    }
    function stepZoom(factor) {
        const base = zoomMotion.running ? zoomMotion.to : zoom
        changeZoom(factor ? base * factor : 1, undefined, true)
    }
    function changeZoom(value, gestureX, animate = false) {
        zoomMotion.stop()
        trackScroll.cancelFlick()
        const playheadX = media.positionMs * scale
        const visibleX = playheadX - trackScroll.contentX
        const anchor = gestureX === undefined
            ? (visibleX >= 0 && visibleX <= trackScroll.width ? visibleX : trackScroll.width / 2)
            : Math.max(0, Math.min(trackScroll.width, gestureX))
        zoomMotion.anchor = anchor
        zoomMotion.time = (anchor + trackScroll.contentX) / scale
        const next = Math.max(1, Math.min(32, value))
        if (animate && !Theme.reduceMotion && next !== zoom) {
            zoomMotion.from = zoom
            zoomMotion.to = next
            zoomMotion.start()
        } else {
            zoom = next
            positionZoom()
        }
    }
    function seekFrame(frames) {
        const fps = studio.project.fps || 30
        const frame = Math.round(media.positionMs * fps / 1000) + frames
        media.seek(Math.max(0, Math.min(media.durationMs, Math.round(frame * 1000 / fps))))
    }
    function jump(direction, markersOnly) {
        let points = markersOnly ? (studio.project.markers || []).map(m => m.atMs) : []
        if (!markersOnly)
            for (const c of studio.project.clips || []) points.push(c.startMs, c.startMs + c.durationMs)
        points = points.filter(ms => direction < 0 ? ms < media.positionMs : ms > media.positionMs)
        if (points.length)
            media.seek(points.reduce((p, n) => direction < 0 ? Math.max(p, n) : Math.min(p, n)))
    }
    readonly property var snapEdges: {
        const edges = []
        for (const marker of studio.project.markers || [])
            edges.push({time: marker.atMs, order: edges.length})
        for (const clip of studio.timelineClips) {
            edges.push({id: clip.id, time: clip.startMs, order: edges.length})
            edges.push({id: clip.id, time: clip.startMs + clip.durationMs, order: edges.length})
        }
        return edges.sort((a, b) => a.time - b.time)
    }
    function snapPosition(at, clip) {
        const free = { start: Math.max(0, Math.round(at)), guide: -1 }
        if (!snapping || !scale) return free
        const radius = 8 / scale
        let delta = radius, offset = 0, bestOrder = Infinity
        function consider(distance, rank) {
            if (at + distance < 0) return
            const magnitude = Math.abs(distance)
            if (magnitude < delta || (magnitude === delta && magnitude < radius && rank < bestOrder)) {
                delta = magnitude
                offset = distance
                bestOrder = rank
            }
        }
        const ends = [at, at + clip.durationMs]
        for (let end = 0; end < ends.length; ++end) {
            const time = ends[end]
            consider(-time, -4 + end)
            consider(media.positionMs - time, -2 + end)
            let lo = 0, hi = snapEdges.length
            while (lo < hi) {
                const mid = Math.floor((lo + hi) / 2)
                if (snapEdges[mid].time < time - radius) lo = mid + 1
                else hi = mid
            }
            for (let i = lo; i < snapEdges.length && snapEdges[i].time <= time + radius; ++i) {
                const edge = snapEdges[i]
                if (edge.id !== clip.id) consider(edge.time - time, edge.order * 2 + end)
            }
        }
        if (bestOrder === Infinity) return free
        const start = Math.round(at + offset)
        return { start, guide: start + ((bestOrder & 1) ? clip.durationMs : 0) }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 5
            spacing: 2
            ActionButton {
                glyph: root.blade ? "editSplit" : "editCursor"
                active: root.blade
                plain: true
                hint: root.blade ? "分割模式 (B)，点击恢复选择 (A)" : "拖动轨道空白处框选片段。" +
                    root.selectModifier + " 点击增减、拖动追加框选，Shift 点击扩选。\nAlt 拖轨道选导出范围。点击切换分割模式 (B)。"
                onClicked: root.blade = !root.blade
            }
            ActionButton {
                glyph: "editUndo"
                plain: true
                hint: "撤销"
                onClicked: studio.undo()
            }
            ActionButton {
                glyph: "editRedo"
                plain: true
                hint: "重做"
                onClicked: studio.redo()
            }
            ActionButton {
                glyph: "editSplit"
                text: "分割"
                plain: true
                enabled: root.canSplit()
                onClicked: root.split()
            }
            ActionButton {
                glyph: "editTrash"
                plain: true
                hint: root.selectedCut ? "移除转场" : "移除片段"
                enabled: !!root.selectedCut || root.selectedIds.length > 0
                onClicked: root.remove()
            }
            Item {
                Layout.fillWidth: true
            }
            ActionButton {
                text: "磁吸"
                hint: "主轨磁吸 (P)"
                active: root.magnetic
                onClicked: root.magnetic = !root.magnetic
            }
            ActionButton {
                text: "吸附"
                hint: "吸附到剪辑点 (N)"
                active: root.snapping
                onClicked: root.snapping = !root.snapping
            }
            ActionButton {
                text: "标记"
                hint: "在播放头添加标记 (M)"
                enabled: !studio.editBlocked && !media.preparingTimeline && media.durationMs > 0
                onClicked: studio.perform("addMarker", {atMs: media.positionMs})
            }
            ActionButton {
                glyph: "editMinus"
                plain: true
                hint: "缩小时间线"
                onClicked: root.stepZoom(1 / 1.5)
            }
            AntSlider {
                Layout.preferredWidth: 74
                from: 1
                to: 32
                value: root.zoom
                onMoved: root.changeZoom(value)
            }
            ActionButton {
                glyph: "editPlus1"
                plain: true
                hint: "放大时间线"
                objectName: "zoomTimelineIn"
                onClicked: root.stepZoom(1.5)
            }
            ActionButton {
                glyph: "editFit"
                plain: true
                hint: "适应窗口"
                onClicked: root.stepZoom(0)
            }
        }
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.line
        }
        RowLayout {
            visible: !!root.taskRow.status
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            LabelText { text: root.taskRow.phase || ""; Layout.fillWidth: true; elide: Text.ElideRight }
            AntProgressBar {
                visible: root.taskRow.status === "running"
                Layout.preferredWidth: 100
                from: 0; to: 100; value: root.taskRow.progress || 0
            }
            LabelText { visible: root.taskRow.status === "running"; text: Math.round(root.taskRow.progress || 0) + "%" }
            ActionButton {
                visible: !studio.busy
                text: root.taskRow.status === "running" ? "取消" : "重试"
                onClicked: {
                    const id = root.taskRow.clipId
                    if (root.taskRow.status === "running") studio.cancelStemSeparation(id)
                    else studio.separateVocals(id, root.taskRow.keep || "both")
                }
            }
        }
        RowLayout {
            visible: ["running", "failed", "cancelled"].includes(root.captionTask.state)
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            LabelText {
                objectName: "captionRecognitionStatus"
                text: root.captionTask.message || "本机识别中"
                Layout.fillWidth: true
                elide: Text.ElideRight
                Accessible.name: text
            }
            AntProgressBar {
                visible: root.captionTask.state === "running"
                indeterminate: true
                Layout.preferredWidth: 72
            }
            ActionButton {
                objectName: "cancelCaptionRecognition"
                visible: root.captionTask.state === "running"
                text: "取消"
                onClicked: studio.cancelCaptions(root.captionTask.clipId)
            }
            ActionButton {
                visible: root.captionTask.state === "failed" && !studio.busy && !root.runningCaptionSource
                text: "重试"
                onClicked: studio.generateCaptions(root.captionTask.clipId)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            Flickable {
                Layout.preferredWidth: 76
                Layout.fillHeight: true
                clip: true
                interactive: false
                contentY: trackScroll.contentY
                contentHeight: trackScroll.contentHeight
                Column {
                width: parent.width
                Rectangle {
                    width: parent.width
                    height: 24
                    color: Theme.inset
                    LabelText {
                        anchors.centerIn: parent
                        text: "轨道"
                        font.pixelSize: 11
                    }
                }
                Repeater {
                    id: trackLabels
                    model: lanes
                    Rectangle {
                        required property string trackType
                        required property string laneId
                        required property string title
                        required property bool shown
                        width: parent.width
                        height: root.laneHeight
                        color: Theme.inset
                        border.color: Theme.line
                        Row {
                            anchors.centerIn: parent
                            spacing: 6
                            ActionButton {
                                objectName: "timelineVisibility-" + trackType + (laneId ? "-" + laneId : "")
                                glyph: shown ? "editEye" : "editEyeOff"
                                hint: (shown ? "隐藏" : "显示") + title + "轨道"
                                Accessible.name: hint
                                plain: true
                                implicitWidth: Theme.controlSm
                                implicitHeight: Theme.controlSm
                                enabled: !root.interactionLocked && !studio.editBlocked
                                onClicked: root.toggleTrack(trackType, laneId, shown)
                            }
                            LabelText {
                                text: title
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                }
                }
            }
            Flickable {
                id: trackScroll
                objectName: "timelineTrackScroll"
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: root.rulerWidth
                contentHeight: Math.max(height, 24 + root.laneHeight * lanes.count)
                clip: true
                acceptedButtons: Qt.NoButton
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.horizontal: ScrollBar {}
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                PointHandler {
                    id: previewPress
                    parent: trackScroll
                    acceptedButtons: Qt.AllButtons
                }
                HoverHandler {
                    id: previewHover
                    parent: trackScroll
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad | PointerDevice.Stylus
                }
                DropArea {
                    id: timelineDrop
                    objectName: "timelineMediaDrop"
                    parent: trackScroll
                    anchors.fill: parent
                    z: 5
                    enabled: !root.interactionLocked && !studio.editBlocked
                    readonly property string targetTrack: drag.source?.draggedStickerId ? "sticker" : drag.source?.draggedAssetTrack || ""
                    function atY(y) {
                        const index = Math.floor((y + trackScroll.contentY - 24) / root.laneHeight)
                        const row = index >= 0 && index < lanes.count ? lanes.get(index) : null
                        return row?.trackType === targetTrack ? index : root.laneIndex(targetTrack)
                    }
                    readonly property var targetLane: laneRows.itemAt(atY(drag.y))
                    readonly property bool draggingTransition: containsDrag && !!drag.source?.draggedTransitionId
                    function cutAt(x, y) {
                        const row = laneRows.itemAt(Math.floor((y + trackScroll.contentY - 24) / root.laneHeight))
                        if (!row || row.trackType !== "video" || row.laneId) return null
                        const cuts = root.transitionCuts
                        const position = (x + trackScroll.contentX) / root.scale
                        let low = 0, high = cuts.length
                        while (low < high) {
                            const middle = Math.floor((low + high) / 2)
                            if (cuts[middle].atMs < position) low = middle + 1
                            else high = middle
                        }
                        const before = cuts[low - 1], after = cuts[low]
                        const cut = before && (!after || position - before.atMs <= after.atMs - position) ? before : after
                        return cut && Math.abs(cut.atMs - position) * root.scale <= 23 ? cut : null
                    }
                    readonly property var hoverCut: draggingTransition ? cutAt(drag.x, drag.y) : null
                    onEntered: event => {
                        if (!event.hasUrls && !event.source?.draggedAssetId && !event.source?.draggedStickerId
                            && !event.source?.draggedTransitionId) event.accepted = false
                    }
                    onDropped: event => {
                        if (event.source?.draggedTransitionId) {
                            const cursor = event.source.mapToItem(trackScroll, 0, 0)
                            const cut = cutAt(cursor.x, cursor.y)
                            if (!cut) { event.accepted = false; return }
                            const preset = event.source.draggedTransitionId
                            studio.perform("setTransition", {rightClipId: cut.rightClipId, transitionId: preset,
                                            durationMs: event.source.transitionDuration})
                            if (root.transitionCuts.some(c => c.rightClipId === cut.rightClipId && c.transitionId === preset))
                                root.selectCut(cut)
                        } else if (event.source?.draggedStickerId) {
                            const cursor = event.source.mapToItem(trackScroll, 0, 0)
                            root.stickerDropped(event.source.draggedStickerId, root.timeAt(cursor.x), root.dropPlacement("sticker", cursor.y))
                        } else if (event.source?.draggedAssetId) {
                            const cursor = event.source.mapToItem(trackScroll, 0, 0)
                            studio.dropTimelineAsset(event.source.draggedAssetId, root.timeAt(cursor.x),
                                root.assetDropPlacement(cursor.y, event.source.draggedAssetTrack))
                        } else if (event.hasUrls) {
                            // Qt rounds drop coordinates after mapping to the item's fractional origin.
                            const scene = mapToItem(null, event.x, event.y)
                            const cursor = trackScroll.mapFromItem(null, Math.round(scene.x), Math.round(scene.y))
                            studio.dropTimelineUrls(event.urls, root.timeAt(cursor.x), root.assetDropPlacement(cursor.y, ""))
                        } else return
                        event.accept(Qt.CopyAction)
                    }
                    Rectangle {
                        visible: timelineDrop.containsDrag && !timelineDrop.draggingTransition && !!timelineDrop.targetLane
                        y: timelineDrop.targetLane?.mapToItem(timelineDrop, 0, 0).y ?? 0
                        width: parent.width
                        height: timelineDrop.targetLane?.height ?? 0
                        color: Theme.focus
                        opacity: .11
                    }
                    Rectangle {
                        visible: timelineDrop.containsDrag && !timelineDrop.draggingTransition
                        x: timelineDrop.drag.x
                        width: 2
                        height: parent.height
                        color: Theme.focus
                    }
                    Rectangle {
                        id: cutGuide
                        visible: !!timelineDrop.hoverCut
                        x: (timelineDrop.hoverCut?.atMs || 0) * root.scale - trackScroll.contentX - width / 2
                        y: 24 + root.laneIndex("video", "") * root.laneHeight - trackScroll.contentY
                        width: 3
                        height: root.laneHeight
                        color: Theme.focus
                    }
                    Rectangle {
                        visible: cutGuide.visible
                        x: Math.max(0, Math.min(timelineDrop.width - width, cutGuide.x - width / 2))
                        y: Math.max(0, cutGuide.y - height)
                        width: guideLabel.implicitWidth + 12
                        height: 19
                        color: Theme.accent
                        radius: 3
                        LabelText {
                            id: guideLabel
                            anchors.centerIn: parent
                            text: timelineDrop.hoverCut?.transitionId ? "替换转场" : "添加转场"
                            color: Theme.accentText
                            font.pixelSize: 11
                        }
                    }
                }
                Rectangle {
                    parent: trackScroll
                    visible: root.trackMoveY >= 0
                    z: 7
                    y: Math.max(23, Math.min(root.trackMoveY, trackScroll.height - 2))
                    width: trackScroll.width
                    height: 2
                    color: Theme.focus
                }
                PinchHandler {
                    id: timelinePinch
                    objectName: "timelinePinch"
                    parent: trackScroll
                    target: null
                    acceptedDevices: PointerDevice.TouchPad | PointerDevice.TouchScreen
                    onScaleChanged: delta => {
                        if (active && delta > 0) {
                            root.changeZoom(root.zoom * delta, centroid.position.x)
                        }
                    }
                }
                WheelHandler {
                    parent: trackScroll
                    acceptedModifiers: Qt.ControlModifier
                    onWheel: event => {
                        const delta = event.pixelDelta.y || event.angleDelta.y
                        if (delta) root.changeZoom(root.zoom * Math.pow(1.2, delta / 120), event.x)
                        event.accepted = true
                    }
                }
                WheelHandler {
                    parent: trackScroll
                    acceptedModifiers: Qt.AltModifier
                    onWheel: event => {
                        trackScroll.contentX = Math.max(0, Math.min(trackScroll.contentWidth - trackScroll.width,
                            trackScroll.contentX - (event.pixelDelta.y || event.angleDelta.y)))
                        event.accepted = true
                    }
                }
                Item {
                    id: trackCanvas
                    width: root.rulerWidth
                    height: trackScroll.contentHeight
                    Rectangle {
                        id: marquee
                        objectName: "timelineClipMarquee"
                        z: 8
                        visible: active
                        property bool active: false
                        property point origin
                        property point tip
                        property bool additive: false
                        property var hits: new Set()
                        x: Math.min(origin.x, tip.x)
                        y: Math.min(origin.y, tip.y)
                        width: Math.abs(tip.x - origin.x)
                        height: Math.abs(tip.y - origin.y)
                        color: Qt.alpha(Theme.focus, .16)
                        border.color: Theme.focus
                        function begin(point, append) {
                            active = false
                            origin = point
                            tip = point
                            additive = append
                            hits = new Set()
                        }
                        function dragTo(point) {
                            if (!active && Math.max(Math.abs(point.x - origin.x), Math.abs(point.y - origin.y)) < 4) return
                            tip = point
                            active = true
                            const ids = new Set()
                            for (let i = 0; i < laneRows.count; ++i) {
                                const row = laneRows.itemAt(i)
                                const top = laneColumn.y + row.y
                                if (y + height < top || y > top + row.height) continue
                                for (const [id, block] of row.blocks) {
                                    if (!block.exiting && block.x <= x + width && block.x + block.width >= x &&
                                        top + block.y <= y + height && top + block.y + block.height >= y) ids.add(id)
                                }
                            }
                            hits = ids
                        }
                        function finish() {
                            if (!active) return false
                            const ids = additive ? [...new Set([...root.selectedIds, ...hits])] : Array.from(hits)
                            const primary = ids.includes(root.selection) ? root.selection : ids[0] || ""
                            studio.setClipSelection(ids, primary)
                            root.selectionAnchor = studio.selectedClipId
                            active = false
                            return true
                        }
                    }
                    Rectangle {
                        objectName: "timelineWorkSelection"
                        visible: (root.rangeFrom >= 0 || root.hasWorkRange) && width > 0
                        x: (root.shownRange.inMs || 0) * root.scale
                        width: Math.max(0, ((root.shownRange.outMs ?? media.durationMs) - (root.shownRange.inMs || 0)) * root.scale)
                        height: Math.max(24, laneColumn.y + laneColumn.height)
                        color: Theme.dark ? "#28e6bb80" : "#28775528"
                        border.color: Theme.dark ? "#e6bb80" : "#775528"
                        z: 6
                    }
                    Repeater {
                        model: studio.project.exportSegments || []
                        Rectangle {
                            required property var modelData
                            x: modelData.inMs * root.scale
                            y: 20
                            width: (modelData.outMs - modelData.inMs) * root.scale
                            height: 3
                            color: Theme.accent
                        }
                    }
                    Item {
                        id: ruler
                        width: parent.width
                        height: 24
                        readonly property real tickWidth: root.tickMs * root.scale
                        readonly property int first: Math.max(0, Math.floor(trackScroll.contentX / tickWidth))
                        Repeater {
                            model: Math.max(0, Math.min(Math.ceil(root.span / root.tickMs) - ruler.first,
                                Math.ceil(trackScroll.width / ruler.tickWidth) + 1))
                            Item {
                                required property int index
                                readonly property real atMs: (ruler.first + index) * root.tickMs
                                x: atMs * root.scale
                                width: ruler.tickWidth
                                height: 24
                                LabelText {
                                    x: 4
                                    text: root.tickMs < 1000 ? root.host.formatTimecode(parent.atMs) : root.host.formatTime(parent.atMs)
                                    color: Theme.secondary
                                    font.pixelSize: 10
                                }
                                Rectangle {
                                    x: 4
                                    y: 18
                                    width: 1
                                    height: 5
                                    color: Theme.muted
                                }
                            }
                        }
                    }
                    MouseArea {
                        id: rulerPointer
                        width: parent.width
                        height: 24
                        preventStealing: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool selectingRange: false
                        property bool scrubbing: false
                        onPressed: m => {
                            if (m.button === Qt.RightButton) {
                                root.showExportMenu(rulerPointer, m.x, m.y)
                                return
                            }
                            selectingRange = !!(m.modifiers & Qt.ShiftModifier)
                            if (selectingRange) root.startRange(mapToItem(trackScroll, m.x, m.y).x)
                            else {
                                scrubbing = true
                                media.beginScrub()
                                media.scrubTo(m.x / root.scale)
                            }
                        }
                        onPositionChanged: m => {
                            if (!(pressedButtons & Qt.LeftButton)) return
                            if (selectingRange) root.updateRange(mapToItem(trackScroll, m.x, m.y).x)
                            else if (scrubbing) media.scrubTo(m.x / root.scale)
                        }
                        onReleased: m => {
                            if (selectingRange) root.endRange()
                            else if (scrubbing) {
                                media.scrubTo(m.x / root.scale)
                                media.endScrub()
                            }
                            selectingRange = false
                            scrubbing = false
                        }
                        onCanceled: {
                            if (scrubbing) media.endScrub()
                            root.rangeFrom = -1
                            selectingRange = false
                            scrubbing = false
                        }
                    }
                    MouseArea {
                        id: laneBackground
                        objectName: "timelineRangeDragArea"
                        width: parent.width
                        y: ruler.height
                        height: Math.max(0, parent.height - y)
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        preventStealing: true
                        property bool boxModifier: false
                        property bool selectingClips: false
                        onPressed: m => {
                            if (m.button === Qt.RightButton) root.showExportMenu(laneBackground, m.x, m.y)
                            else {
                                boxModifier = !root.blade && !!(m.modifiers & Qt.ControlModifier)
                                selectingClips = !root.blade && !(m.modifiers & (Qt.AltModifier | Qt.ShiftModifier))
                                marquee.begin(mapToItem(trackCanvas, m.x, m.y), boxModifier)
                                if (!selectingClips) root.startRange(mapToItem(trackScroll, m.x, m.y).x)
                            }
                        }
                        onPositionChanged: m => {
                            if (!(pressedButtons & Qt.LeftButton) || root.interactionLocked || studio.editBlocked) return
                            if (selectingClips) marquee.dragTo(mapToItem(trackCanvas, m.x, m.y))
                            else root.updateRange(mapToItem(trackScroll, m.x, m.y).x)
                        }
                        onReleased: m => {
                            if (m.button !== Qt.LeftButton || marquee.finish() || root.endRange() || boxModifier) return
                            root.selectOne("")
                            media.seek(m.x / root.scale)
                        }
                        onCanceled: {
                            root.rangeFrom = -1
                            marquee.active = false
                        }
                    }
                    Column {
                        id: laneColumn
                        y: 24
                        width: parent.width
                        Repeater {
                            id: laneRows
                            model: lanes
                            Rectangle {
                                id: lane
                                objectName: "timelineLane-" + trackType + (laneId ? "-" + laneId : "")
                                required property string trackType
                                required property string laneId
                                width: root.rulerWidth
                                height: root.laneHeight
                                color: Theme.surface
                                border.color: Theme.line
                                clip: true
                                property var blocks: new Map()
                                property string shownProject: ""
                                Repeater {
                                    model: lane.trackType === "video" && !lane.laneId ? root.markedCuts : []
                                    AbstractButton {
                                        id: cutBadge
                                        required property var modelData
                                        required property int index
                                        objectName: "timelineTransition-" + modelData.rightClipId
                                        readonly property bool selected: root.selectedCut?.rightClipId === modelData.rightClipId
                                        readonly property real distanceToNeighbor: Math.min(
                                            modelData.atMs - (root.markedCuts[index - 1]?.atMs ?? -Infinity),
                                            (root.markedCuts[index + 1]?.atMs ?? Infinity) - modelData.atMs)
                                        width: Math.max(2, Math.min(40, distanceToNeighbor * root.scale))
                                        height: Math.min(25, lane.height - 4)
                                        x: modelData.atMs * root.scale - width / 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        z: 6
                                        enabled: !root.blade && !root.interactionLocked && !studio.editBlocked
                                        hoverEnabled: true
                                        Accessible.name: modelData.name + "转场，" + root.host.formatTimecode(modelData.atMs)
                                        ToolTip.visible: hovered
                                        ToolTip.text: modelData.name + " · " + (modelData.durationMs / 1000).toFixed(2) + " 秒"
                                        background: Rectangle {
                                            radius: 4
                                            color: cutBadge.selected ? Theme.accent : cutBadge.hovered ? Theme.hover : Theme.raised
                                            border.color: cutBadge.selected || cutBadge.visualFocus ? Theme.focus : Theme.strongLine
                                        }
                                        contentItem: ThemedIcon {
                                            source: "icons/editTrans.svg"
                                            sourceSize: Qt.size(18, 18)
                                            color: cutBadge.selected ? Theme.accentText : Theme.text
                                        }
                                        onClicked: root.selectCut(modelData)
                                    }
                                }
                                function flashEdit(start, operation, duration) {
                                    flashMotion.stop()
                                    editFlash.atMs = start
                                    editFlash.spanMs = operation === "cut" ? 0 : duration
                                    editFlash.border.color = operation === "remove" ? Theme.danger : Theme.focus
                                    editFlash.color = operation === "cut" ? Theme.focus : "transparent"
                                    editFlash.opacity = 1
                                    flashMotion.restart()
                                }
                                Rectangle {
                                    id: editFlash
                                    property real atMs: 0
                                    property real spanMs: 0
                                    x: Math.max(0, atMs * root.scale - (spanMs ? 0 : 2))
                                    width: spanMs ? Math.max(6, spanMs * root.scale) : 4
                                    objectName: "timelineEditMark-" + lane.trackType
                                    z: 6
                                    y: 2
                                    height: lane.height - 4
                                    visible: opacity > 0
                                    opacity: 0
                                    radius: 4
                                    border.width: 2
                                }
                                SequentialAnimation {
                                    id: flashMotion
                                    PauseAnimation { duration: Theme.reduceMotion ? 490 : 190 }
                                    NumberAnimation { target: editFlash; property: "opacity"; to: 0; duration: Theme.reduceMotion ? 0 : 250; easing.type: Easing.OutQuad }
                                }
                                // Keep adjacent clips mounted while scrolling between viewport-sized pages.
                                readonly property int page: Math.floor(trackScroll.contentX / Math.max(320,trackScroll.width))
                                readonly property real windowScale: root.scale
                                readonly property real viewportWidth: trackScroll.width
                                property bool windowed: false
                                onPageChanged: if (windowed) syncClips(true)
                                onWindowScaleChanged: if (windowed) syncClips(true)
                                onViewportWidthChanged: if (windowed) syncClips(true)
                                function syncClips(scrolling = false) {
                                    const projectId = studio.projectId || ""
                                    const switched = shownProject !== projectId
                                    if (switched) {
                                        flashMotion.stop()
                                        editFlash.opacity = 0
                                        for (const block of blocks.values()) {
                                            block.visible = false
                                            block.destroy()
                                        }
                                        blocks.clear()
                                        shownProject = projectId
                                    }
                                    const animate = !scrolling && !switched && !Theme.reduceMotion
                                    const animateNew = animate && studio.busy && !["subtitle", "voice"].includes(lane.trackType)
                                    const alive = new Set()
                                    const members = root.clipLayout.tracks.get(lane.trackType)?.get(lane.laneId) || []
                                    windowed = members.length > 96
                                    const scale = switched ? root.rulerWidth / root.span * root.initialZoom() / root.zoom : root.scale
                                    const span = Math.max(320, trackScroll.width) / Math.max(.000001,scale)
                                    const from = (page-0.5)*span, until = (page+2.5)*span
                                    for (const clip of members) {
                                        if (windowed && (clip.startMs > until || clip.startMs+clip.durationMs < from)
                                                && clip.id !== root.selection && !blocks.get(clip.id)?.moving) continue
                                        alive.add(clip.id)
                                        let block = blocks.get(clip.id)
                                        if (!block) {
                                            block = clipComponent.createObject(lane, {
                                                modelData: clip,
                                                displayedStart: clip.startMs,
                                                displayedDuration: clip.durationMs,
                                                reveal: animateNew ? 0 : 1
                                            })
                                            blocks.set(clip.id, block)
                                            if (animateNew) block.showClip()
                                        } else {
                                            block.updateClip(clip, animate)
                                        }
                                    }
                                    for (const [id, block] of blocks) {
                                        if (alive.has(id) || block.exiting)
                                            continue
                                        if (animate)
                                            block.hideClip()
                                        else {
                                            blocks.delete(id)
                                            block.destroy()
                                        }
                                    }
                                }
                                Component.onCompleted: syncClips()
                                Connections {
                                    target: Theme
                                    function onReduceMotionChanged() {
                                        if (!Theme.reduceMotion) return
                                        for (const [id, block] of lane.blocks) {
                                            if (block.exiting) {
                                                lane.blocks.delete(id)
                                                block.visible = false
                                                block.destroy()
                                            } else block.settleNow()
                                        }
                                    }
                                }
                                Connections {
                                    target: root
                                    function onClipLayoutChanged() { lane.syncClips() }
                                }
                                Component {
                                    id: clipComponent
                                    Rectangle {
                                        id: block
                                        objectName: "timelineClip-" + modelData.id
                                        Accessible.role: Accessible.ListItem
                                        Accessible.name: block.clipName
                                        Accessible.selected: block.marked
                                        readonly property bool marked: marquee.active
                                            ? marquee.hits.has(modelData.id) || (marquee.additive && root.selectedIdSet.has(modelData.id))
                                            : root.selectedIdSet.has(modelData.id)
                                        required property var modelData
                                        property real displayedStart
                                        property real displayedDuration
                                        property real reveal: 1
                                        property bool exiting: false
                                        property bool assistantMotion: false
                                        property real moveOrigin: 0
                                        property real replacementProgress: 1
                                        function settleNow() {
                                            startMotion.stop()
                                            durationMotion.stop()
                                            revealMotion.stop()
                                            replacementMotion.stop()
                                            displayedStart = modelData.startMs
                                            displayedDuration = modelData.durationMs
                                            reveal = 1
                                            replacementProgress = 1
                                        }
                                        function markReplacement() {
                                            if (!Theme.reduceMotion) replacementMotion.restart()
                                        }
                                        function updateClip(next, animate) {
                                            if (exiting)
                                                showClip()
                                            if (next.assetId !== modelData.assetId) {
                                                replacementMotion.stop()
                                                replacementProgress = 1
                                            }
                                            if (next.startMs !== modelData.startMs) {
                                                startMotion.stop()
                                                if (animate) {
                                                    assistantMotion = studio.busy
                                                    moveOrigin = displayedStart
                                                    startMotion.from = displayedStart
                                                    startMotion.to = next.startMs
                                                    startMotion.start()
                                                } else
                                                    displayedStart = next.startMs
                                            }
                                            if (next.durationMs !== modelData.durationMs) {
                                                durationMotion.stop()
                                                if (animate) {
                                                    durationMotion.to = next.durationMs
                                                    durationMotion.start()
                                                } else
                                                    displayedDuration = next.durationMs
                                            }
                                            modelData = next
                                        }
                                        function showClip() {
                                            exiting = false
                                            revealMotion.stop()
                                            revealMotion.to = 1
                                            revealMotion.duration = studio.busy ? 300 : 210
                                            revealMotion.start()
                                        }
                                        function hideClip() {
                                            exiting = true
                                            revealMotion.stop()
                                            revealMotion.to = 0
                                            revealMotion.duration = studio.busy ? 290 : 155
                                            revealMotion.start()
                                        }
                                        NumberAnimation {
                                            id: startMotion; target: block; property: "displayedStart"
                                            duration: block.assistantMotion ? 360 : 200
                                            easing.type: Easing.InOutCubic
                                        }
                                        Rectangle {
                                            parent: block.parent
                                            objectName: "timelineMoveOrigin-" + block.modelData.id
                                            visible: block.assistantMotion && startMotion.running
                                            x: block.moveOrigin * root.scale
                                            y: block.y
                                            width: block.width
                                            height: block.height
                                            radius: block.radius
                                            color: "transparent"
                                            border.color: Theme.focus
                                            border.width: 2
                                            opacity: .72
                                        }
                                        NumberAnimation { id: durationMotion; target: block; property: "displayedDuration"; duration: 200; easing.type: Easing.InOutCubic }
                                        NumberAnimation {
                                            id: replacementMotion; target: block; property: "replacementProgress"
                                            from: 0; to: 1; duration: 300; easing.type: Easing.OutCubic
                                        }
                                        NumberAnimation {
                                            id: revealMotion
                                            target: block
                                            property: "reveal"
                                            easing.type: Easing.InOutQuad
                                            onFinished: {
                                                if (block.exiting && lane.blocks.get(block.modelData.id) === block) {
                                                    lane.blocks.delete(block.modelData.id)
                                                    block.destroy()
                                                }
                                            }
                                        }
                                        enabled: !exiting
                                        opacity: reveal * (modelData.disabled ? 0.38 : 1)
                                        property var asset: root.host.assetFor(modelData.assetId)
                                        property real shift: 0
                                        property real trimOffset: 0
                                        readonly property bool moving: Math.abs(shift) > 3
                                        readonly property var landing: moving
                                            ? root.snapPosition(modelData.startMs + shift / root.scale, modelData)
                                            : ({ start: modelData.startMs, guide: -1 })
                                        readonly property string clipName: modelData.track === "sticker"
                                            ? (modelData.graphic?.title || modelData.stickerText || StickerCatalog.templates.find(art => art.id === modelData.stickerId)?.name || "贴纸")
                                            : modelData.text || asset.name || "片段"
                                        z: moving || trimGrip.pressed ? 5 : root.selection === modelData.id ? 3 : marked ? 2 : 1
                                        x: (moving ? landing.start : displayedStart) * root.scale +
                                           (exiting ? Math.max(6, displayedDuration * root.scale) * .44 * (1 - reveal) : 0)
                                        y: moving && !Theme.reduceMotion ? 1 : 3
                                        width: Math.max(6, (displayedDuration + trimOffset) * root.scale) * (0.12 + 0.88 * reveal)
                                        height: lane.height - 6
                                        radius: 4
                                        clip: true
                                        color: modelData.track === "sticker" ? (Theme.dark ? "#524568" : "#eadcf9")
                                            : modelData.track === "subtitle" ? (Theme.dark ? "#594832" : "#fae9c9")
                                            : modelData.track === "video" ? (Theme.dark ? "#33574f" : "#c6ddd6") : (Theme.dark ? "#344b46" : "#dcece7")
                                        readonly property bool nearViewport: x + width >= trackScroll.contentX - 120 &&
                                            x <= trackScroll.contentX + trackScroll.width + 120
                                        property var frames: asset.filmstrip || []
                                        property bool hasPictures: modelData.track === "video" && (frames.length > 0 || !!asset.thumbnail)
                                        property bool hasWave: ["audio", "voice"].includes(modelData.track) && (asset.waveform || []).length > 0
                                        readonly property real sourceSpanMs: modelData.sourceDurationMs ?? (modelData.durationMs * (modelData.speed || 1))
                                        property real totalMs: Math.max(1, asset.durationMs || modelData.durationMs)
                                        Row {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            height: Math.max(0, parent.height - 14)
                                            visible: block.hasPictures
                                            Repeater {
                                                model: block.hasPictures && block.nearViewport ? Math.max(1, Math.min(96, Math.ceil(block.width / 55))) : 0
                                                Image {
                                                    required property int index
                                                    width: block.width / Math.max(1, Math.min(96, Math.ceil(block.width / 55)))
                                                    height: parent.height
                                                    source: {
                                                        if (!block.frames.length)
                                                            return block.asset.thumbnail || ""
                                                        const count = Math.max(1, Math.min(96, Math.ceil(block.width / 55)))
                                                        const center = (block.modelData.inMs || 0) + (index + 0.5) * block.sourceSpanMs / count
                                                        return block.frames[Math.min(block.frames.length - 1, Math.floor(center / block.totalMs * block.frames.length))]
                                                    }
                                                    asynchronous: true
                                                    fillMode: Image.PreserveAspectCrop
                                                    clip: true
                                                }
                                            }
                                        }
                                        Waveform {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            anchors.margins: 2
                                            height: Math.max(3, parent.height - 16)
                                            peaks: block.hasWave && block.nearViewport ? block.asset.waveform : []
                                            gain: block.modelData.volume ?? 1
                                            Behavior on gain {
                                                enabled: !Theme.reduceMotion
                                                NumberAnimation { duration: 190; easing.type: Easing.OutCubic }
                                            }
                                            startFraction: (block.modelData.inMs || 0) / block.totalMs
                                            endFraction: ((block.modelData.inMs || 0) + block.sourceSpanMs) / block.totalMs
                                        }
                                        Rectangle {
                                            visible: block.hasPictures
                                            width: parent.width
                                            height: 15
                                            color: (Theme.dark ? "#31574f" : "#345c51")
                                        }
                                        LabelText {
                                            x: 4
                                            y: 0
                                            width: Math.max(0, parent.width - 8)
                                            height: block.hasPictures || block.hasWave ? 15 : parent.height
                                            text: (block.modelData.separatedFrom && !block.modelData.audioStem ? "原声 · " : "")
                                                + (block.modelData.audioStem ? block.asset.name : block.clipName)
                                            color: block.hasPictures ? (Theme.dark ? Theme.text : Theme.inverseText) : Theme.text
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                        }
                                        Rectangle {
                                            anchors.fill: parent
                                            radius: 4
                                            color: "transparent"
                                            border.width: !block.marked ? 1 : root.selectedIds.length > 1 && root.selection === block.modelData.id ? 3 : 2
                                            border.color: block.marked ? Theme.focus : (Theme.dark ? "#637871" : "#aabcb6")
                                        }
                                        Rectangle {
                                            visible: block.replacementProgress < 1 && !Theme.reduceMotion
                                            width: 3; height: parent.height - 4; y: 2
                                            x: (parent.width - width) * block.replacementProgress
                                            color: Theme.focus
                                            opacity: 1 - block.replacementProgress
                                        }
                                        Rectangle {
                                            parent: lane
                                            z: 6
                                            objectName: "snapGuide-" + block.modelData.id
                                            visible: block.moving && block.landing.guide >= 0 && block.enabled && lane.visible
                                            x: block.landing.guide * root.scale - 1
                                            width: 2
                                            height: lane.height
                                            color: Theme.focus
                                        }
                                        MouseArea {
                                            id: clipGrip
                                            objectName: "timelineGrip-" + block.modelData.id
                                            anchors.fill: parent
                                            preventStealing: true
                                            cursorShape: root.blade ? Qt.CrossCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                                            property bool contextual: false
                                            property bool selectingRange: false
                                            property bool selectingClips: false
                                            property real initialX
                                            property real initialY
                                            onPressed: m => {
                                                const point = mapToItem(trackScroll, m.x, m.y)
                                                initialX = point.x + trackScroll.contentX
                                                initialY = point.y
                                                contextual = m.button === Qt.RightButton ||
                                                    (Qt.platform.os === "osx" && !!(m.modifiers & Qt.MetaModifier))
                                                selectingRange = !contextual && !!(m.modifiers & (Qt.ShiftModifier | Qt.AltModifier))
                                                selectingClips = !contextual && !selectingRange && !root.blade && !!(m.modifiers & Qt.ControlModifier)
                                                if (selectingRange) { root.startRange(point.x); return }
                                                if (selectingClips) { marquee.begin(mapToItem(trackCanvas, m.x, m.y), true); return }
                                                root.selectOne(block.modelData.id)
                                                if (contextual && !studio.editBlocked) {
                                                    if (root.showsRangeAt(root.timeAt(point.x))) root.showExportMenu(clipGrip, m.x, m.y)
                                                    else {
                                                        const pos = mapToItem(clipMenu.parent, m.x, m.y)
                                                        clipMenu.popup(pos.x, pos.y)
                                                    }
                                                }
                                            }
                                            onPositionChanged: m => {
                                                if (!pressed || contextual || root.blade || studio.editBlocked) return
                                                const point = mapToItem(trackScroll, m.x, m.y)
                                                if (selectingRange) { root.updateRange(point.x); return }
                                                if (selectingClips) { marquee.dragTo(mapToItem(trackCanvas, m.x, m.y)); return }
                                                block.shift = Math.max(-block.modelData.startMs * root.scale, point.x + trackScroll.contentX - initialX)
                                                root.trackMoveY = Math.abs(point.y - initialY) >= 14 ? Math.max(0, point.y) : -1
                                            }
                                            onReleased: m => {
                                                if (contextual) return
                                                if (selectingRange) {
                                                    if (!root.endRange() && !root.blade && (m.modifiers & Qt.ShiftModifier))
                                                        root.extendTo(block.modelData)
                                                    selectingRange = false
                                                    return
                                                }
                                                if (selectingClips) {
                                                    if (!marquee.finish()) root.toggleClip(block.modelData.id)
                                                    selectingClips = false
                                                    return
                                                }
                                                const point = mapToItem(trackScroll, m.x, m.y)
                                                const dragged = block.moving
                                                const destination = block.landing.start
                                                const vertical = Math.abs(point.y - initialY) >= 14
                                                block.shift = 0
                                                root.trackMoveY = -1
                                                if (studio.editBlocked) return
                                                if (root.blade) {
                                                    const step = (studio.project.fps || 30) / 1000
                                                    const at = Math.round(Math.round((block.modelData.startMs + m.x / root.scale) * step) / step)
                                                    if (at > block.modelData.startMs && at < block.modelData.startMs + block.modelData.durationMs) {
                                                        media.seek(at)
                                                        studio.perform("split", {clipId: block.modelData.id, atMs: at})
                                                    }
                                                } else if (dragged || vertical) {
                                                    startMotion.stop()
                                                    block.displayedStart = destination
                                                    const placement = vertical ? root.dropPlacement(block.modelData.track, point.y) : ({})
                                                    studio.perform("move", Object.assign(placement, {
                                                        clipId: block.modelData.id,
                                                        startMs: destination,
                                                        magnetic: root.magnetic
                                                    }))
                                                    if (!startMotion.running) block.displayedStart = block.modelData.startMs
                                                } else
                                                    media.seek(Math.max(0, block.modelData.startMs + m.x / root.scale))
                                            }
                                            onCanceled: {
                                                if (selectingRange) { root.rangeFrom = -1; selectingRange = false }
                                                if (selectingClips) { marquee.active = false; selectingClips = false }
                                                root.trackMoveY = -1
                                                if (block.moving && !Theme.reduceMotion) {
                                                    startMotion.stop()
                                                    startMotion.from = block.landing.start
                                                    startMotion.to = block.modelData.startMs
                                                    startMotion.start()
                                                }
                                                block.shift = 0
                                            }
                                            onDoubleClicked: {
                                                if (block.modelData.track === "subtitle")
                                                    studio.panel = "字幕"
                                                else if (block.modelData.track === "sticker")
                                                    studio.panel = "贴纸"
                                            }
                                        }
                                        MouseArea {
                                            id: trimGrip
                                            preventStealing: true
                                            objectName: "stickerTrim-" + block.modelData.id
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            anchors.right: parent.right
                                            width: 9
                                            visible: block.modelData.track === "sticker" && root.selection === block.modelData.id &&
                                                (pressed || block.width >= 22) && !root.blade
                                            hoverEnabled: true
                                            cursorShape: Qt.SizeHorCursor
                                            property real originX
                                            onPressed: mouse => {
                                                if (mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier | Qt.AltModifier | Qt.MetaModifier)) {
                                                    mouse.accepted = false
                                                    return
                                                }
                                                originX = mapToItem(lane, mouse.x, mouse.y).x
                                            }
                                            onPositionChanged: mouse => {
                                                if (!pressed) return
                                                const offset = (mapToItem(lane, mouse.x, mouse.y).x - originX) / root.scale
                                                block.trimOffset = Math.max(1 - block.modelData.durationMs, Math.round(offset))
                                            }
                                            onReleased: {
                                                const duration = block.modelData.durationMs + block.trimOffset
                                                block.trimOffset = 0
                                                if (duration !== block.modelData.durationMs)
                                                    studio.perform("setSticker", {clipId: block.modelData.id, durationMs: duration})
                                            }
                                            onCanceled: block.trimOffset = 0
                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 2
                                                height: Math.min(15, parent.height - 4)
                                                radius: 1
                                                color: Theme.focus
                                                opacity: parent.containsMouse || parent.pressed ? 1 : .56
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Repeater {
                        model: studio.project.markers || []
                        Rectangle {
                            required property var modelData
                            objectName: "timelineMarker-" + modelData.id
                            x: Math.max(0, modelData.atMs * root.scale - 3)
                            y: 14
                            width: 6
                            height: 8
                            radius: 2
                            color: (Theme.dark ? "#f0bc78" : "#8a602d")
                            TapHandler { onTapped: media.seek(parent.modelData.atMs) }
                        }
                    }
                    Rectangle {
                        visible: root.previewTimeMs >= 0 && root.previewTimeMs !== media.positionMs
                        x: root.previewTimeMs * root.scale
                        width: 1
                        height: parent.height - 8
                        color: Theme.secondary
                    }
                    Rectangle {
                        x: media.positionMs * root.scale
                        width: 1
                        height: parent.height - 8
                        color: Theme.primary
                        Rectangle {
                            width: 7
                            height: 8
                            x: -3
                            color: Theme.primary
                            radius: 2
                        }

                    }
                }
            }
        }
    }
}

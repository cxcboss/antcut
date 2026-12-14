import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Ant.Media 1.0

AntDialog {
    id: sheet
    objectName: "finishToolsDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: Math.min(760, parent ? parent.width - 32 : 760)
    height: Math.min(620, parent ? parent.height - 32 : 620)
    title: "竖屏构图与成品质检"
    standardButtons: Dialog.Close
    property bool qualityTab: false
    property var omitted: []
    property int reviewEnd: 0
    property bool reviewing: false
    readonly property var plan: studio.portraitReport || ({})
    property var exportsReady: []
    property bool recordsDirty: false
    property var selectedRecord: null
    property string scanRequest: ""
    property string portraitRequest: ""
    property string workspace: ""
    property int dialogEpoch: 0
    readonly property string cancelRequest: {
        if (!visible || workspace !== studio.projectId || !studio.finishToolsRunning) return ""
        if (portraitRequest && plan.status === "running" && plan.requestId === portraitRequest) return portraitRequest
        return quality.status === "running" ? scanRequest : ""
    }
    readonly property bool recordMatches: !recordsDirty && sameRecord(selectedRecord, exportsReady[records.currentIndex])
    readonly property var quality: {
        const report = studio.qualityReport || {}
        if (!scanRequest || report.requestId !== scanRequest) return {}
        if (report.status === "ready" && (selectedRecord ?
                report.exportId !== selectedRecord.id || report.projectId !== selectedRecord.projectId ||
                report.recordPath !== selectedRecord.path : !!report.exportId || !!report.projectId))
            return {status:"failed", message:"导出记录已变化，请重选。"}
        return report
    }
    readonly property var shots: plan.projectId === studio.project.id ? plan.rows || [] : []
    readonly property var selectedShots: shots.filter(s => s.transform && !omitted.includes(s.clipId)).map(s => s.clipId)
    readonly property bool planCurrent: plan.projectId === studio.project.id && plan.revision === studio.project.revision
    function time(ms) {
        ms = Math.max(0, Math.round(ms || 0))
        return Math.floor(ms / 60000) + ":" + String(Math.floor(ms / 1000) % 60).padStart(2,"0")
                + "." + String(ms % 1000).padStart(3,"0")
    }
    function sameRecord(a, b) {
        return !!a && !!b && a.id === b.id && a.path === b.path && a.projectId === b.projectId
    }
    function releaseScan() {
        const request = scanRequest
        scanRequest = ""
        if (request) studio.releaseFinishRequest(request, workspace)
    }
    function clearReport() {
        releaseScan()
        stopReview()
    }
    function selectRecord(row) {
        const index = exportsReady.findIndex(t => sameRecord(t, row))
        const changed = index < 0 || !sameRecord(row, selectedRecord)
        if (changed) {
            releaseScan()
            selectedRecord = index < 0 ? null : exportsReady[index]
        }
        records.currentIndex = index
        if (changed) stopReview()
    }
    function refreshRecords() {
        const tasks = studio.exportTasks
        const seen = new Set(), duplicates = new Set()
        for (const t of tasks) {
            if (seen.has(t.id)) duplicates.add(t.id)
            seen.add(t.id)
        }
        const next = tasks.filter(t => t.status === "completed" && !duplicates.has(t.id) &&
                [t.id, t.path, t.projectId].every(v => typeof v === "string" && v.trim().length))
            .map(t => ({id:t.id, path:t.path, projectId:t.projectId, label:(t.name || "视频") + "  ·  " + t.path}))
        // Deferring the model must not defer revoking a vanished or moved record.
        if (selectedRecord && !next.some(t => sameRecord(t, selectedRecord))) selectRecord(null)
        if (recordsDirty) return
        // Ignore progress-only changes. Never replace choices under a pressed delegate.
        if (next.length === exportsReady.length &&
                next.every((t, i) => sameRecord(t, exportsReady[i]) && t.label === exportsReady[i].label)) return
        if (records.popup.visible) {
            recordsDirty = true
            records.popup.close()
            return
        }
        exportsReady = next
        if (selectedRecord) selectRecord(selectedRecord)
        else records.currentIndex = -1
    }
    function finishRecordsRefresh() {
        if (!recordsDirty) return
        recordsDirty = false
        if (visible) refreshRecords()
        if (selectedRecord) selectRecord(selectedRecord)
        else records.currentIndex = -1
    }
    function activateRecord(index) {
        if (recordsDirty || !records.enabled || index !== records.currentIndex) return
        const target = records.model[index]
        refreshRecords()
        selectRecord(!recordsDirty && target && studio.finishedRecordMatches(target.path, target.id, target.projectId)
                     ? target : null)
    }
    function openExport(row) {
        qualityTab = true
        open()
        selectRecord(row?.status === "completed" ? row : null)
        scanRecord()
    }
    function scanRecord() {
        if (!visible || !qualityTab || studio.finishToolsRunning || !recordMatches) return
        const target = selectedRecord
        refreshRecords()
        clearReport()
        if (!recordMatches || !sameRecord(target, selectedRecord) || studio.finishToolsRunning) return
        const previous = studio.qualityReport.requestId
        const epoch = dialogEpoch
        const scope = workspace
        studio.scanFinishedRecord(target.path, target.id, target.projectId)
        claimReport(previous, epoch, scope, sameRecord(target, selectedRecord))
    }
    function claimReport(previous, epoch, scope, targetUnchanged) {
        const result = studio.qualityReport
        if (!result.requestId || result.requestId === previous) return
        if (!visible || !qualityTab || dialogEpoch !== epoch || scope !== studio.projectId || !targetUnchanged) {
            studio.releaseFinishRequest(result.requestId, scope)
            return
        }
        if (result.reason === "record_changed") selectRecord(null)
        scanRequest = result.requestId || ""
    }
    function startPortrait() {
        omitted = []
        const previous = plan.requestId
        const epoch = dialogEpoch
        const scope = workspace
        studio.analyzePortrait()
        if (plan.status !== "running" || !plan.requestId || plan.requestId === previous) return
        if (visible && dialogEpoch === epoch && scope === studio.projectId) portraitRequest = plan.requestId
        else studio.releaseFinishRequest(plan.requestId, scope)
    }
    function releaseDialogRequests() {
        ++dialogEpoch
        studio.releaseFinishRequest(portraitRequest, workspace)
        portraitRequest = ""
        chooseFile.owner = null
        selectRecord(null)
    }
    function stopReview() {
        if (previewFrame.player.playing) previewFrame.player.playPause()
        if (reviewing) previewFrame.player.closeSource()
        reviewing = false
    }
    function playRange(start, end) {
        if (selectedRecord) refreshRecords()
        if (!visible || !qualityTab || recordsDirty || quality.status !== "ready" || !quality.canPreview) return
        const request = scanRequest
        const scope = workspace
        if (!studio.finishedReviewCurrent(request, scope)) {
            selectRecord(null)
            return
        }
        const player = previewFrame.player
        if (!reviewing && !player.openSource(quality.asset)) return
        reviewing = true
        if (scanRequest !== request || !studio.finishedReviewCurrent(request, scope)) {
            selectRecord(null)
            return
        }
        if (media.playing) media.playPause()
        reviewEnd = end
        player.seek(start)
        if (!player.playing) player.playPause()
    }
    onAboutToShow: {
        ++dialogEpoch
        workspace = studio.projectId
        refreshRecords()
    }
    onAboutToHide: releaseDialogRequests()
    onQualityTabChanged: if (!qualityTab) stopReview()

    Connections {
        target: studio
        function onExportsChanged() {
            if (!sheet.visible) return
            sheet.refreshRecords()
            const target = sheet.selectedRecord
            if (target && !studio.finishedRecordMatches(target.path, target.id, target.projectId)) sheet.selectRecord(null)
        }
        function onProjectChanged() {
            if (!sheet.visible || sheet.workspace === studio.projectId) return
            sheet.releaseDialogRequests()
            sheet.workspace = studio.projectId
        }
    }
    Connections {
        target: records.popup
        function onClosed() {
            if (sheet.recordsDirty) Qt.callLater(sheet.finishRecordsRefresh)
        }
    }
    Connections {
        target: previewFrame.player
        function onPositionChanged() {
            if (sheet.reviewing && previewFrame.player.playing && previewFrame.player.positionMs >= sheet.reviewEnd)
                previewFrame.player.playPause()
        }
    }
    FileDialog {
        id: chooseFile
        property var owner: null
        title: "选择要质检的成片"
        nameFilters: ["视频文件 (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.mts *.m2ts)", "所有文件 (*)"]
        onRejected: owner = null
        onAccepted: {
            const pick = owner
            owner = null
            const file = String(selectedFile)
            if (!pick || pick.workspace !== studio.projectId || pick.epoch !== sheet.dialogEpoch ||
                    !sheet.visible || !sheet.qualityTab ||
                    studio.finishToolsRunning || !file.startsWith("file:")) return
            sheet.selectRecord(null)
            const previous = studio.qualityReport.requestId
            studio.scanFinishedVideo(file, "")
            sheet.claimReport(previous, pick.epoch, pick.workspace, !sheet.selectedRecord)
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            ActionButton { text: "竖屏构图"; active: !sheet.qualityTab; onClicked: sheet.qualityTab = false }
            ActionButton { text: "成品质检"; active: sheet.qualityTab; onClicked: sheet.qualityTab = true }
            Item { Layout.fillWidth: true }
            ActionButton {
                property var pressedRequest: null
                visible: !!sheet.cancelRequest
                text: "取消分析"
                onPressed: pressedRequest = {id: sheet.cancelRequest, workspace: sheet.workspace, epoch: sheet.dialogEpoch}
                onCanceled: pressedRequest = null
                onClicked: {
                    const original = pressedRequest
                    pressedRequest = null
                    if (original && original.id === sheet.cancelRequest && original.epoch === sheet.dialogEpoch)
                        studio.cancelFinishRequest(original.id, original.workspace)
                }
            }
        }
        ColumnLayout {
            visible: !sheet.qualityTab
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            RowLayout {
                LabelText {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "分析启用的主轨镜头，预览 9∶16 裁切。已手调的镜头会保留原有参数。"
                }
                ActionButton {
                    objectName: "analyzePortraitButton"
                    primary: true
                    enabled: !studio.finishToolsRunning && !!studio.project.id && !studio.busy
                    text: sheet.plan.status === "running" ? "正在取帧…" : "分析镜头"
                    onClicked: sheet.startPortrait()
                }
            }
            LabelText {
                Layout.fillWidth: true
                color: Theme.secondary
                wrapMode: Text.Wrap
                text: !studio.project.id ? "请打开要调整的草稿。" : sheet.plan.projectId !== studio.project.id ? "" :
                      sheet.plan.status === "applied" ? "构图已应用，可在时间线上撤销或调整单个镜头。" :
                      sheet.plan.status === "running" ? "正在从各镜头的源区间取帧…" : sheet.plan.message ? sheet.plan.message :
                      sheet.shots.length ? (sheet.planCurrent ? sheet.plan.width + " × " + sheet.plan.height + "  ·  "
                        + sheet.shots.length + " 个主轨镜头，" + sheet.plan.cropped + " 个可裁切，" + sheet.plan.protected + " 个已有构图" :
                        "草稿已变化，请重新分析。") : ""
                visible: text.length > 0
            }
            ListView {
                id: shotsList
                objectName: "portraitShotList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: sheet.shots
                clip: true
                spacing: 5
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: shot
                    required property var modelData
                    width: shotsList.width - 8
                    height: 80
                    color: Theme.inset
                    radius: 6
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 9
                        AntCheckBox {
                            visible: !!shot.modelData.transform && sheet.planCurrent && sheet.plan.status === "ready"
                            Accessible.name: "应用该镜头裁切"
                            checked: !sheet.omitted.includes(shot.modelData.clipId)
                            onToggled: sheet.omitted = checked ? sheet.omitted.filter(x => x !== shot.modelData.clipId)
                                                               : sheet.omitted.concat([shot.modelData.clipId])
                        }
                        Image {
                            Layout.preferredWidth: 38
                            Layout.fillHeight: true
                            fillMode: Image.PreserveAspectFit
                            visible: !!shot.modelData.thumbnail
                            source: shot.modelData.thumbnail || ""
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            LabelText { Layout.fillWidth: true; textFormat: Text.PlainText; text: shot.modelData.name || "画面片段"; font.weight: Font.DemiBold }
                            LabelText { Layout.fillWidth: true; font.pixelSize: 11; color: Theme.secondary; text: sheet.time(shot.modelData.startMs) + " – " + sheet.time(shot.modelData.startMs + shot.modelData.durationMs) }
                            LabelText { Layout.fillWidth: true; text: shot.modelData.message; font.pixelSize: 12 }
                        }
                        ActionButton {
                            text: "定位镜头"
                            enabled: (sheet.planCurrent || sheet.plan.status === "applied") && !studio.busy
                            onClicked: {
                                const clip = (studio.project.clips || []).find(c => c.id === shot.modelData.clipId)
                                if (!clip) return
                                studio.selectedClipId = clip.id
                                media.seek(clip.startMs)
                                sheet.close()
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton {
                    objectName: "applyPortraitButton"
                    primary: true
                    enabled: !studio.finishToolsRunning && !studio.busy && sheet.plan.status === "ready" && sheet.planCurrent &&
                             (!!sheet.plan.changeCanvas || sheet.selectedShots.length > 0)
                    text: sheet.plan.changeCanvas ? "应用竖屏画布和所选裁切" : "应用所选裁切"
                    onClicked: studio.applyPortraitSuggestions(sheet.selectedShots)
                }
            }
        }
        ColumnLayout {
            visible: sheet.qualityTab
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                AntComboBox {
                    id: records
                    objectName: "finishExportRecord"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: sheet.exportsReady
                    textRole: "label"
                    valueRole: "id"
                    displayText: sheet.recordMatches ? currentText : count ? "选择导出记录" : "暂无已完成的导出"
                    enabled: count > 0 && !studio.finishToolsRunning
                    onActivated: index => sheet.activateRecord(index)
                }
                ActionButton {
                    objectName: "scanExportRecord"
                    primary: true
                    text: "扫描导出记录"
                    enabled: !studio.finishToolsRunning && sheet.recordMatches
                    onClicked: sheet.scanRecord()
                }
                ActionButton {
                    text: "选成品文件…"
                    enabled: !studio.finishToolsRunning
                    onClicked: {
                        chooseFile.owner = {workspace: studio.projectId, epoch: sheet.dialogEpoch}
                        chooseFile.open()
                    }
                }
            }
            LabelText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                text: studio.finishToolsRunning && !sheet.scanRequest ? "另有分析进行中" :
                      sheet.quality.status === "running" ? "正在扫描成片的黑场、静帧、静音和响度…" :
                      sheet.quality.message || (sheet.quality.status === "ready" ? sheet.quality.asset.name + "  ·  "
                        + sheet.time(sheet.quality.durationMs) + (sheet.quality.hasAudio ? "  ·  整体响度 " + sheet.quality.loudness
                        + " LUFS  ·  真峰值 " + sheet.quality.peak + " dBTP" : "  ·  无音轨") :
                        "扫描超过 0.4 秒的近黑画面、1 秒的静帧和 2 秒的静音，并测量整片响度。")
                textFormat: Text.PlainText
            }
            ActionButton {
                visible: sheet.quality.status === "ready" && !!sheet.quality.canPreview && !sheet.reviewing
                text: "预览整部成片"
                onClicked: sheet.playRange(0,sheet.quality.durationMs)
            }
            Rectangle {
                visible: sheet.reviewing
                color: "black"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(155,sheet.height/4)
                SourceFrame { id: previewFrame; visible: false }
                PreviewSurface { anchors.fill: parent; engine: sheet.reviewing ? previewFrame.player : null }
                ActionButton {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 4
                    text: "关闭预览"
                    onClicked: sheet.stopReview()
                }
            }
            ListView {
                id: issues
                objectName: "qualityFindingList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 5
                model: sheet.quality.rows || []
                ScrollBar.vertical: ScrollBar {}
                LabelText {
                    anchors.centerIn: parent
                    visible: sheet.quality.status === "ready" && issues.count === 0
                    text: "未检出需要复看的片段"
                    color: Theme.secondary
                }
                delegate: Rectangle {
                    id: finding
                    required property var modelData
                    width: issues.width - 8
                    height: 52
                    color: Theme.inset
                    radius: 6
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            LabelText { Layout.fillWidth: true; text: finding.modelData.label; font.weight: finding.modelData.expected ? Font.Normal : Font.DemiBold }
                            LabelText { color: Theme.secondary; font.pixelSize: 11; text: sheet.time(finding.modelData.startMs) + " – " + sheet.time(finding.modelData.endMs) }
                        }
                        ActionButton {
                            text: "播放此段"
                            enabled: !!sheet.quality.canPreview
                            onClicked: sheet.playRange(finding.modelData.startMs,finding.modelData.endMs)
                        }
                    }
                }
            }
            LabelText { visible: !!sheet.quality.truncated; text: "结果超过 2,000 项，当前显示前 2,000 项。"; color: Theme.secondary }
        }
    }
}

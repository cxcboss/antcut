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
    readonly property var quality: studio.qualityReport || ({})
    readonly property var shots: plan.projectId === studio.project.id ? plan.rows || [] : []
    readonly property var selectedShots: shots.filter(s => s.transform && !omitted.includes(s.clipId)).map(s => s.clipId)
    readonly property bool planCurrent: plan.projectId === studio.project.id && plan.revision === studio.project.revision
    readonly property var exportsReady: studio.exportTasks.filter(t => t.status === "completed" && t.path)
    function time(ms) {
        ms = Math.max(0, Math.round(ms || 0))
        return Math.floor(ms / 60000) + ":" + String(Math.floor(ms / 1000) % 60).padStart(2,"0")
                + "." + String(ms % 1000).padStart(3,"0")
    }
    function openExport(row) {
        qualityTab = true
        open()
        if (!studio.finishToolsRunning) scan(row.path, row.id)
    }
    function scan(path, id) {
        stopReview()
        studio.scanFinishedVideo(String(path), id)
    }
    function stopReview() {
        if (previewFrame.player.playing) previewFrame.player.playPause()
        if (reviewing) previewFrame.player.closeSource()
        reviewing = false
    }
    function playRange(start, end) {
        const player = previewFrame.player
        if (!reviewing && !player.openSource(quality.asset)) return
        if (media.playing) media.playPause()
        reviewing = true
        reviewEnd = end
        player.seek(start)
        if (!player.playing) player.playPause()
    }
    onClosed: stopReview()
    onQualityTabChanged: if (!qualityTab) stopReview()

    Connections {
        target: previewFrame.player
        function onPositionChanged() {
            if (sheet.reviewing && previewFrame.player.playing && previewFrame.player.positionMs >= sheet.reviewEnd)
                previewFrame.player.playPause()
        }
    }
    FileDialog {
        id: chooseFile
        title: "选择要质检的成片"
        nameFilters: ["视频文件 (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.mts *.m2ts)", "所有文件 (*)"]
        onAccepted: sheet.scan(selectedFile, "")
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            ActionButton { text: "竖屏构图"; active: !sheet.qualityTab; onClicked: sheet.qualityTab = false }
            ActionButton { text: "成品质检"; active: sheet.qualityTab; onClicked: sheet.qualityTab = true }
            Item { Layout.fillWidth: true }
            ActionButton {
                visible: studio.finishToolsRunning
                text: "取消分析"
                onClicked: studio.cancelFinishAnalysis()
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
                    onClicked: { sheet.omitted = []; studio.analyzePortrait() }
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
                    Layout.fillWidth: true
                    model: sheet.exportsReady.map(t => t.name + "  ·  " + t.path)
                    displayText: count ? currentText : "暂无已完成的导出"
                    enabled: count > 0 && !studio.finishToolsRunning
                }
                ActionButton {
                    objectName: "scanExportRecord"
                    primary: true
                    text: "扫描导出记录"
                    enabled: !studio.finishToolsRunning && records.currentIndex >= 0 && records.currentIndex < sheet.exportsReady.length
                    onClicked: { const row = sheet.exportsReady[records.currentIndex]; sheet.scan(row.path,row.id) }
                }
                ActionButton { text: "选成品文件…"; enabled: !studio.finishToolsRunning; onClicked: chooseFile.open() }
            }
            LabelText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                text: sheet.quality.status === "running" ? "正在扫描成片的黑场、静帧、静音和响度…" :
                      sheet.quality.message || (sheet.quality.status === "ready" ? sheet.quality.asset.name + "  ·  "
                        + sheet.time(sheet.quality.durationMs) + (sheet.quality.hasAudio ? "  ·  整体响度 " + sheet.quality.loudness
                        + " LUFS  ·  真峰值 " + sheet.quality.peak + " dBTP" : "  ·  无音轨") :
                        "扫描超过 0.4 秒的近黑画面、1 秒的静帧和 2 秒的静音，并测量整片响度。")
                textFormat: Text.PlainText
            }
            ActionButton {
                visible: sheet.quality.status === "ready" && !sheet.reviewing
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
                        ActionButton { text: "播放此段"; onClicked: sheet.playRange(finding.modelData.startMs,finding.modelData.endMs) }
                    }
                }
            }
            LabelText { visible: !!sheet.quality.truncated; text: "结果超过 2,000 项，当前显示前 2,000 项。"; color: Theme.secondary }
        }
    }
}

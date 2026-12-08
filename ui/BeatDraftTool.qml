import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0

AntDialog {
    id: root
    objectName: "beatDraftDialog"
    title: "卡点草稿"
    anchors.centerIn: Overlay.overlay
    width: Math.min(890, (parent ? parent.width : 900) - 32)
    height: Math.min(540, (parent ? parent.height : 580) - 32)
    modal: true
    standardButtons: Dialog.NoButton

    property var choices: []
    property int targetSeconds: 15
    readonly property var draft: visible && studio.beatDraft ? studio.beatDraft : ({})
    readonly property var shots: draft.shots || []
    readonly property var player: playerLoader.item ? playerLoader.item.player : null
    readonly property int previewVersion: draft.previewVersion || 0
    readonly property bool needsAnalysis: !shots.length || ["project_changed", "preview_source_changed", "commit_rejected"].includes(draft.reason)
    function seconds(ms) { return (Number(ms || 0) / 1000).toFixed(2) }
    function clearPreview() {
        if (player) player.closeSource()
        studio.clearBeatDraft()
    }
    function refreshPreview() {
        if (visible && player && shots.length) studio.loadBeatPreview(player)
    }
    onPreviewVersionChanged: if (previewVersion > 0) Qt.callLater(refreshPreview)
    onAboutToShow: {
        if (media.playing) media.playPause()
        choices = studio.beatMusicChoices()
        music.currentIndex = choices.length ? 0 : -1
        studio.clearBeatDraft()
    }
    onClosed: clearPreview()

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            LabelText { text: "配乐" }
            AntComboBox {
                id: music
                objectName: "beatMusicChoice"
                Layout.fillWidth: true
                Layout.minimumWidth: 95
                model: root.choices
                textRole: "label"
                displayText: currentIndex >= 0 ? currentText : "尚无可用配乐"
                enabled: !root.draft.busy
                onActivated: root.clearPreview()
            }
            InspectorNumber {
                id: length
                objectName: "beatTargetLength"
                Layout.preferredWidth: 100
                amount: root.targetSeconds
                minimum: 4
                maximum: 180
                label: "目标时长（4 至 180 秒）"
                suffix: "秒"
                enabled: !root.draft.busy
                onEdited: number => {
                    if (root.targetSeconds === number) return
                    root.targetSeconds = number
                    root.clearPreview()
                }
            }
            AntComboBox {
                id: cadence
                objectName: "beatCadence"
                Layout.preferredWidth: 86
                model: ["每 2 拍", "每 4 拍", "每 8 拍"]
                currentIndex: 1
                enabled: !root.draft.busy
                Accessible.name: "镜头切换频率"
                onActivated: {
                    if (!root.shots.length) return
                    studio.replanBeatDraft([2, 4, 8][currentIndex])
                    currentIndex = [2, 4, 8].indexOf(studio.beatDraft.cadence)
                }
            }
            ActionButton {
                objectName: "generateBeatDraftAction"
                text: root.draft.busy ? "分析中…" : (root.needsAnalysis ? "生成预览" : "重新编排")
                enabled: !root.draft.busy && music.currentIndex >= 0 && !studio.busy
                onClicked: {
                    if (!root.needsAnalysis) {
                        studio.replanBeatDraft([2, 4, 8][cadence.currentIndex])
                        return
                    }
                    if (root.player) root.player.closeSource()
                    studio.generateBeatDraft(root.choices[music.currentIndex].key,
                                             root.targetSeconds, [2, 4, 8][cadence.currentIndex])
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 430
                Layout.minimumWidth: 140
                spacing: 5
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: Theme.inset
                    radius: Theme.controlRadius
                    Loader {
                        id: playerLoader
                        anchors.fill: parent
                        active: root.visible && root.shots.length > 0
                        onLoaded: root.refreshPreview()
                        sourceComponent: Item {
                            property alias player: holder.player
                            SourceFrame { id: holder; visible: false }
                            PreviewSurface { anchors.fill: parent; engine: holder.player }
                            Connections {
                                target: holder.player
                                function onMediaError(message) {
                                    previewError.text = message
                                    previewError.visible = true
                                }
                                function onFrameChanged() {
                                    if (holder.player.hasPreviewFrame) previewError.visible = false
                                }
                            }
                            LabelText {
                                id: previewError
                                anchors.centerIn: parent
                                width: parent.width - 32
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                                visible: false
                            }
                        }
                    }
                    LabelText {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        visible: !root.shots.length
                        color: Theme.secondary
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        text: root.draft.busy ? "正在分析配乐节拍…" : (root.choices.length ?
                              "选择配乐后生成预览" : "先将至少 4 秒的音频导入项目素材库")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ActionButton {
                        objectName: "playBeatDraftAction"
                        text: root.player && root.player.playing ? "暂停" : "播放"
                        enabled: !!root.player && root.player.durationMs > 0
                        onClicked: {
                            if (root.player.positionMs >= root.player.durationMs - 40) root.player.seek(0)
                            root.player.playPause()
                        }
                    }
                    AntSlider {
                        Layout.fillWidth: true
                        from: 0
                        to: root.draft.durationMs || 1
                        value: root.player ? root.player.positionMs : 0
                        enabled: !!root.player && root.shots.length > 0
                        onMoved: if (root.player) root.player.seek(value)
                        Accessible.name: "草稿预览进度"
                    }
                    LabelText {
                        font.pixelSize: 11
                        text: root.seconds(root.player ? root.player.positionMs : 0) + " / " + root.seconds(root.draft.durationMs) + " 秒"
                    }
                }
            }
            ColumnLayout {
                Layout.preferredWidth: 296
                Layout.minimumWidth: 178
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6
                LabelText {
                    font.weight: Font.DemiBold
                    text: root.shots.length ? "镜头编排 · " + root.shots.length + " 段 · " + root.draft.bpm + " BPM" : "镜头编排"
                }
                ListView {
                    id: shotList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: root.shots
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        height: 55
                        radius: Theme.controlRadius
                        color: root.player && root.player.positionMs >= modelData.startMs &&
                               root.player.positionMs < modelData.startMs + modelData.durationMs ? Theme.selected : Theme.inset
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 9
                            spacing: 4
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 20
                                spacing: 0
                                LabelText { Layout.fillWidth: true; text: row.modelData.name; font.weight: Font.DemiBold }
                                LabelText {
                                    Layout.fillWidth: true
                                    text: root.seconds(row.modelData.startMs) + " – " +
                                          root.seconds(row.modelData.startMs + row.modelData.durationMs) + " 秒"
                                    color: Theme.secondary
                                    font.pixelSize: 11
                                }
                                TapHandler { onTapped: if (root.player) root.player.seek(row.modelData.startMs) }
                            }
                            ActionButton {
                                text: "换镜头"
                                plain: true
                                enabled: !row.modelData.locked
                                onClicked: studio.changeBeatShot(row.index)
                            }
                            ActionButton {
                                text: row.modelData.locked ? "已锁" : "锁定"
                                active: !!row.modelData.locked
                                hint: "调整切换频率时保留这个镜头和两侧切点"
                                onClicked: studio.lockBeatShot(row.index)
                            }
                        }
                    }
                }
            }
        }
        LabelText {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            visible: !!root.draft.message
            text: root.draft.message || ""
        }
        LabelText {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: root.shots.length > 0 && root.draft.durationMs < root.draft.targetMs
            text: "可用画面排至 " + root.seconds(root.draft.durationMs) + " 秒。"
            color: Theme.secondary
        }
        RowLayout {
            Layout.fillWidth: true
            LabelText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                font.pixelSize: 12
                text: !root.shots.length ? "按实测节拍排列视频，确认后写入时间线。" :
                      (root.draft.destination.reuseMusic ? "画面从所选配乐的起点开始，配乐保留原长。" :
                      root.draft.destination.atMs > 0 ? "画面和配乐将追加到 " + root.seconds(root.draft.destination.atMs) + " 秒。" :
                      "画面和配乐将从时间线起点开始。") + "新镜头原声默认静音。"
            }
            ActionButton { text: "关闭"; onClicked: root.close() }
            ActionButton {
                objectName: "commitBeatDraftAction"
                primary: true
                text: "应用到时间线"
                enabled: root.shots.length > 0 && !root.draft.busy && !studio.busy
                onClicked: if (studio.commitBeatDraft()) root.close()
            }
        }
    }
}

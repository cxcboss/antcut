import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0

AntDialog {
    id: root
    objectName: "shotSearchTool"
    title: "素材搜索"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 24 : 880, 920)
    height: Math.min(parent ? parent.height - 28 : 590, 610)
    standardButtons: Dialog.Close

    readonly property var state: studio.shotSearch || ({})
    readonly property var player: shotFrame.player
    property var chosen: ({})
    property string observedProject: ""
    property double observedRevision: -1
    property string notice: ""
    property bool playingRange: false

    function timecode(ms) {
        const n = Math.max(0, Math.round(ms || 0))
        const pad = (v, count) => String(v).padStart(count, "0")
        return pad(Math.floor(n / 3600000), 2) + ":" + pad(Math.floor(n / 60000) % 60, 2)
                + ":" + pad(Math.floor(n / 1000) % 60, 2) + "." + pad(n % 1000, 3)
    }
    function stopPreview() {
        playingRange = false
        player.closeSource()
        chosen = ({})
    }
    function search(keepNotice = false) {
        stopPreview()
        if (!keepNotice) notice = ""
        studio.requestShotSearch(query.text, allSource.checked)
    }
    function preview(hit) {
        const asset = studio.shotPreviewAsset(hit.id)
        if (!asset.id) { notice = studio.error; stopPreview(); return }
        if (media.playing) media.playPause()
        stopPreview()
        if (!player.openSource(asset)) { notice = "无法播放原片，请检查素材。"; return }
        chosen = hit
        notice = ""
        player.seek(hit.inMs)
        playingRange = true
        if (!player.playing) player.playPause()
    }
    function togglePlayback() {
        if (!chosen.id) return
        if (player.playing) { playingRange = false; player.playPause(); return }
        if (player.positionMs >= chosen.outMs - 1 || player.positionMs < chosen.inMs) player.seek(chosen.inMs)
        playingRange = true
        player.playPause()
    }
    onOpened: {
        if (observedProject !== (studio.project.id || "")) {
            allSource.checked = false
            query.clear()
        }
        observedProject = studio.project.id || ""
        observedRevision = studio.project.revision || 0
        if (media.playing) media.playPause()
        search()
        query.forceActiveFocus()
    }
    onClosed: {
        stopPreview()
        if (state.indexing) studio.cancelShotIndex()
    }
    Connections {
        target: studio
        function onShotSearchChanged() {
            if (root.visible && studio.shotSearch.searching && root.chosen.id) root.stopPreview()
        }
        function onProjectChanged() {
            if (!root.visible) return
            if (root.observedProject !== (studio.project.id || "")) { root.close(); return }
            const revision = studio.project.revision || 0
            if (revision !== root.observedRevision) {
                root.observedRevision = revision
                refresh.restart()
            }
        }
    }
    Timer { id: refresh; interval: 100; onTriggered: if (root.visible) root.search(true) }
    Connections {
        target: root.player
        function onPositionChanged() {
            if (root.playingRange && root.chosen.id && root.player.positionMs >= root.chosen.outMs) {
                root.playingRange = false
                if (root.player.playing) root.player.playPause()
                root.player.seek(Math.max(root.chosen.inMs, root.chosen.outMs - 1))
            }
        }
        function onMediaError(message) { root.notice = message; root.playingRange = false }
    }
    contentItem: ColumnLayout {
        spacing: 9
        RowLayout {
            Layout.fillWidth: true
            AntField {
                id: query
                objectName: "shotSearchQuery"
                Layout.fillWidth: true
                glyph: "homeSearch"
                maximumLength: 240
                placeholderText: "搜画面、画面里的文字或台词，多个关键词用空格隔开"
                onAccepted: root.search()
            }
            ActionButton { text: "搜索"; primary: true; enabled: !root.state.searching; onClicked: root.search() }
            AntCheckBox {
                id: allSource
                text: "搜索完整原片"
                enabled: !root.state.indexing
                ToolTip.visible: hovered
                ToolTip.text: "默认搜索时间线已启用的区间，未使用的素材搜索整条原片"
                onToggled: root.search()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 450
                Layout.fillHeight: true
                spacing: 6
                LabelText {
                    text: root.state.searching ? "正在读取索引…" : "找到 " + (root.state.total || 0) + " 个镜头"
                          + ((root.state.total || 0) > 300 ? " · 显示前 300 个" : "")
                    color: Theme.secondary
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 7
                    color: Theme.inset
                    border.color: Theme.line
                    ListView {
                        id: found
                        objectName: "shotSearchResults"
                        anchors.fill: parent
                        anchors.margins: 4
                        clip: true
                        spacing: 3
                        model: root.state.rows || []
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            id: hit
                            required property var modelData
                            width: ListView.view.width
                            height: 74
                            leftPadding: 9
                            rightPadding: 11
                            Accessible.name: modelData.name + "，" + root.timecode(modelData.inMs) + "，" + modelData.evidence
                            contentItem: ColumnLayout {
                                spacing: 2
                                LabelText { Layout.fillWidth: true; textFormat: Text.PlainText; text: hit.modelData.name; font.weight: Font.DemiBold }
                                LabelText {
                                    Layout.fillWidth: true
                                    text: root.timecode(hit.modelData.inMs) + " – " + root.timecode(hit.modelData.outMs) + "  ·  " + hit.modelData.kind
                                    font.pixelSize: 11; color: Theme.secondary
                                }
                                LabelText { Layout.fillWidth: true; textFormat: Text.PlainText; text: hit.modelData.evidence }
                            }
                            background: Rectangle {
                                radius: Theme.controlRadius
                                color: root.chosen.id === hit.modelData.id ? Theme.selected : hit.hovered ? Theme.hover : "transparent"
                                border.color: hit.visualFocus ? Theme.focus : "transparent"
                            }
                            onClicked: root.preview(modelData)
                        }
                    }
                    LabelText {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        visible: !found.count && !root.state.searching
                        text: root.state.searchError || (!indexSource.count ? "当前范围没有可搜索的视频。" :
                                "没有找到镜头。可换个词，或在下方给素材建立本机索引。")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        color: Theme.muted
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 382
                Layout.fillHeight: true
                LabelText { text: "原片试看"; color: Theme.secondary }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 7
                    color: Theme.inset
                    border.color: Theme.line
                    SourceFrame { id: shotFrame; visible: false }
                    PreviewSurface { anchors.fill: parent; visible: !!root.chosen.id; engine: visible ? root.player : null }
                    LabelText { anchors.centerIn: parent; visible: !root.chosen.id; text: "点选镜头试看"; color: Theme.muted }
                }
                LabelText {
                    Layout.fillWidth: true
                    visible: !!root.chosen.id
                    text: root.timecode(root.player.positionMs) + "  /  " + root.timecode(root.chosen.outMs)
                    color: Theme.secondary
                }
                LabelText {
                    Layout.fillWidth: true
                    visible: !!root.chosen.id
                    textFormat: Text.PlainText
                    text: (root.chosen.kind === "转写台词" ? "" : "取样 " + root.timecode(root.chosen.sampleMs) + "  ·  ")
                          + (root.chosen.evidence || "")
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                }
                RowLayout {
                    ActionButton { text: root.player.playing ? "暂停" : "播放片段"; enabled: !!root.chosen.id; onClicked: root.togglePlayback() }
                    ActionButton {
                        objectName: "appendSearchShot"
                        text: "加入主轨末尾"
                        primary: true
                        enabled: !!root.chosen.id && !studio.busy
                        onClicked: {
                            const ok = studio.appendSearchShot(root.chosen.id)
                            if (ok) { root.stopPreview(); root.notice = "镜头已加入主轨末尾"; }
                            else root.notice = studio.error
                        }
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "本机索引"; color: Theme.secondary }
            AntComboBox {
                id: indexSource
                objectName: "shotIndexSource"
                Layout.fillWidth: true
                model: root.state.assets || []
                textRole: "name"
                valueRole: "id"
                enabled: count > 0 && !root.state.indexing
                displayText: currentIndex < 0 ? "没有可索引的视频" : currentText
            }
            LabelText {
                readonly property var row: (root.state.assets || [])[indexSource.currentIndex] || ({})
                text: row.id ? (!row.available ? "原片失效" : row.indexed ? "已有内容记录" : "待建立索引") : ""
                color: Theme.secondary
            }
            ActionButton {
                objectName: "shotBuildIndex"
                text: root.state.indexing ? "停止索引" : "检测镜头并识别"
                enabled: !!root.state.indexing || !!((root.state.assets || [])[indexSource.currentIndex] || {}).available
                onClicked: {
                    root.notice = ""
                    if (root.state.indexing) studio.cancelShotIndex()
                    else studio.indexShotAsset(indexSource.currentValue)
                }
            }
        }
        LabelText {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            visible: !!text
            text: root.notice || root.state.indexMessage ||
                "本机按切换点抽帧识别画面和文字。已转写的台词也可搜索。"
            color: Theme.secondary
            wrapMode: Text.Wrap
        }
    }
}

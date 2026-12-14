import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0

AntDialog {
    id: root
    objectName: "speechReviewDialog"
    anchors.centerIn: Overlay.overlay
    title: "口播文稿"
    modal: true
    width: Math.min(850, (parent ? parent.width : 920) - 40)
    height: Math.min(550, (parent ? parent.height : 620) - 40)
    standardButtons: Dialog.NoButton

    property var sourceChoices: []
    property var checkedRows: ({})
    property int previewEnd: -1
    property bool previewReady: false
    property string previewError: ""
    readonly property var review: studio.speechReview
    readonly property bool recognizing: review.state === "running"
    readonly property bool hasTranscript: review.state === "succeeded"
    readonly property var player: previewLoader.item ? previewLoader.item.player : null

    function seconds(ms) { return (Number(ms || 0) / 1000).toFixed(2) }
    function updateChoices() {
        const doc = studio.project
        const assets = doc.assets || []
        sourceChoices = (doc.clips || []).filter(clip => {
            if (clip.disabled || clip.audioDetached || clip.pairId || clip.libraryAudioKind) return false
            if (clip.track !== "audio" && clip.track !== "voice" && (clip.track !== "video" || clip.videoLane)) return false
            const asset = assets.find(item => item.id === clip.assetId)
            return !!asset && asset.kind !== "image" && asset.hasAudio !== false
        }).map(clip => {
            const asset = assets.find(item => item.id === clip.assetId)
            return {key: clip.id, label: (asset.name || "口播片段") + " · " + seconds(clip.startMs) + " 秒"}
        })
        const selected = sourceChoices.findIndex(item => item.key === studio.selectedClipId)
        sourceChoice.currentIndex = selected >= 0 ? selected : (sourceChoices.length ? 0 : -1)
    }
    function resetPreview() {
        previewEnd = -1
        previewReady = false
        previewError = ""
        checkedRows = ({})
        if (player) player.closeSource()
    }
    function listen(row) {
        if (!player || !previewReady || row.playInMs >= row.playOutMs) return
        if (player.playing) player.playPause()
        previewEnd = row.playOutMs
        player.seek(row.playInMs)
        player.playPause()
    }
    onAboutToShow: {
        if (media.playing) media.playPause()
        studio.clearSpeechReview()
        resetPreview()
        updateChoices()
    }
    onClosed: {
        resetPreview()
        studio.clearSpeechReview()
    }

    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            LabelText { text: "口播片段" }
            AntComboBox {
                id: sourceChoice
                objectName: "speechReviewSource"
                Layout.fillWidth: true
                textRole: "label"
                model: root.sourceChoices
                displayText: currentIndex < 0 ? "没有可选的口播片段" : currentText
                enabled: !root.recognizing
                onActivated: {
                    root.resetPreview()
                    studio.clearSpeechReview()
                }
            }
            ActionButton {
                objectName: "speechReviewGenerate"
                text: root.recognizing ? "取消识别" : "识别文稿"
                enabled: sourceChoice.currentIndex >= 0 && !studio.busy
                onClicked: {
                    if (root.recognizing) {
                        studio.cancelCaptions(root.review.clipId)
                        return
                    }
                    root.resetPreview()
                    studio.prepareSpeechReview(root.sourceChoices[sourceChoice.currentIndex].key)
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            Rectangle {
                Layout.preferredWidth: 255
                Layout.minimumWidth: 130
                Layout.fillHeight: true
                color: Theme.inset
                radius: Theme.controlRadius
                Loader {
                    id: previewLoader
                    anchors.fill: parent
                    active: root.visible && root.hasTranscript
                    onLoaded: root.previewReady = studio.loadSpeechReviewPreview(item.player)
                    sourceComponent: Item {
                        property alias player: holder.player
                        SourceFrame { id: holder; visible: false }
                        PreviewSurface { anchors.fill: parent; engine: holder.player }
                        Connections {
                            target: holder.player
                            function onPositionChanged() {
                                if (root.previewEnd >= 0 && holder.player.positionMs >= root.previewEnd) {
                                    root.previewEnd = -1
                                    if (holder.player.playing) holder.player.playPause()
                                }
                            }
                            function onMediaError(message) { root.previewError = message }
                        }
                    }
                }
                LabelText {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    text: root.previewError || (!root.hasTranscript ? "口播试听" : (root.review.track === "video" ? "" : "原声试听"))
                    color: root.previewError ? Theme.danger : Theme.secondary
                }
                ActionButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    text: "暂停"
                    visible: !!root.player && root.player.playing
                    onClicked: root.player.playPause()
                }
            }
            ListView {
                id: transcript
                objectName: "speechReviewRows"
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: root.review.rows || []
                clip: true
                spacing: 4
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: line
                    required property int index
                    required property var modelData
                    width: Math.max(0, transcript.width - 13)
                    height: row.implicitHeight + 12
                    color: selected ? Theme.pressed : Theme.surface
                    radius: Theme.controlRadius
                    readonly property bool selected: !!root.checkedRows[index]
                    RowLayout {
                        id: row
                        anchors.fill: parent
                        anchors.margins: 6
                        AntCheckBox {
                            checked: line.selected
                            Accessible.name: "剪去该区间"
                            onToggled: {
                                const next = Object.assign({}, root.checkedRows)
                                if (checked) next[line.index] = true
                                else delete next[line.index]
                                root.checkedRows = next
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            LabelText {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: line.modelData.text || "长停顿候选"
                            }
                            LabelText {
                                color: Theme.secondary
                                font.pixelSize: 11
                                text: root.seconds(line.modelData.sourceInMs) + "–" + root.seconds(line.modelData.sourceOutMs) + " 秒"
                                      + (line.modelData.kind === "repeat" ? " · 疑似重说" : line.modelData.kind === "filler" ? " · 疑似语气词" : "")
                            }
                        }
                        ActionButton {
                            text: "试听"
                            plain: true
                            enabled: root.previewReady
                            onClicked: root.listen(line.modelData)
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            LabelText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: root.review.state === "failed" ? Theme.danger : Theme.secondary
                text: root.review.message || "本机识别片段原声，生成后可逐段试听。"
            }
            ActionButton { text: "关闭"; onClicked: root.close() }
            ActionButton {
                objectName: "speechReviewApply"
                text: "剪去已选"
                primary: true
                enabled: root.hasTranscript && Object.keys(root.checkedRows).length > 0 && !studio.busy
                onClicked: if (studio.applySpeechReview(Object.keys(root.checkedRows).map(Number))) root.close()
            }
        }
    }
}

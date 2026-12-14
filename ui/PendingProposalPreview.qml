import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Ant.Media 1.0
import "PendingProposalFormat.js" as ProposalFormat

AntDialog {
    id: root
    objectName: "pendingProposalPreview"
    // The backend receives the separate SourceFrame.player, never the timeline player.
    required property var backend
    required property var timelinePlayer
    property var sourcePlayer: null
    required property string currentProjectId
    property string proposalId: ""
    property string projectId: ""
    property var proposal: ({})
    property Item returnFocus: null
    property var fallbackFocus: null
    property string playbackError: ""
    readonly property var previewPlayer: playerLoader.item ? playerLoader.item.player : null
    readonly property var changes: proposal.changes || []
    readonly property bool sameProject: !!projectId && currentProjectId === projectId
    readonly property bool pending: sameProject && !!proposal.id && proposal.state === "pending"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    title: "剪辑草稿预览"
    standardButtons: Dialog.NoButton
    width: Math.min(860, (parent ? parent.width : 860) - 32)
    height: Math.min(596, (parent ? parent.height : 596) - 32)
    function currentProposal(id) {
        const available = backend.pendingProposals || []
        return available.find(p => p.id === id && p.projectId === currentProjectId) || ({})
    }
    function openFor(id, sourceControl) {
        const item = currentProposal(id)
        if (!item.id || item.state !== "pending") return false
        proposalId = id
        projectId = currentProjectId
        proposal = backend.pendingProposal(id) || ({})
        if (!pending) {
            proposalId = ""; projectId = ""; proposal = ({})
            return false
        }
        returnFocus = sourceControl || null
        playbackError = ""
        if (timelinePlayer?.playing) timelinePlayer.playPause()
        if (sourcePlayer?.playing && sourcePlayer !== timelinePlayer) sourcePlayer.playPause()
        open()
        return true
    }
    function refresh() {
        if (!visible) return
        if (!sameProject || currentProposal(proposalId).state !== "pending") {
            close()
            return
        }
        const updated = backend.pendingProposal(proposalId) || ({})
        if (JSON.stringify(updated) !== JSON.stringify(proposal)) proposal = updated
        if (!pending) close()
    }
    function beginPreview() {
        if (!visible || !pending || !previewPlayer || previewPlayer === timelinePlayer) return
        // UI never calculates or writes the proposed timeline. The host validates
        // the captured proposal and supplies the preview to this isolated player.
        backend.loadPendingProposalPreview(proposalId, previewPlayer)
    }
    function stopPreview() {
        if (previewPlayer) {
            if (previewPlayer.playing) previewPlayer.playPause()
            previewPlayer.closeSource()
        }
    }
    function closeIfAccepted(apply) {
        if (!pending) return
        if (apply ? backend.applyPendingProposal(proposalId) : backend.discardPendingProposal(proposalId))
            close()
    }
    onCurrentProjectIdChanged: if (visible && !sameProject) close()
    onAboutToHide: stopPreview()
    onClosed: {
        const focusItem = returnFocus
        const restore = sameProject
        const closedProject = projectId
        proposalId = ""; projectId = ""; proposal = ({})
        playbackError = ""
        returnFocus = null
        if (restore) Qt.callLater(() => {
            if (currentProjectId !== closedProject) return
            if (focusItem?.visible && focusItem.enabled) focusItem.forceActiveFocus()
            else if (fallbackFocus) fallbackFocus()
        })
    }
    Connections {
        target: root.backend
        function onJobsChanged() { root.refresh() }
    }
    Connections {
        target: studio
        function onProjectChanged() { root.refresh() }
    }
    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            LabelText {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                text: ProposalFormat.stateTitle(root.proposal)
            }
            LabelText {
                text: ProposalFormat.time(root.proposal.durationBeforeMs) + " → " +
                      ProposalFormat.time(root.proposal.durationAfterMs)
                color: Theme.secondary
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 440
                Layout.minimumWidth: 180
                spacing: 4
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.controlRadius
                    color: Theme.inset
                    clip: true
                    Loader {
                        id: playerLoader
                        objectName: "pendingProposalPlayerLoader"
                        anchors.fill: parent
                        active: root.visible && root.pending
                        sourceComponent: Item {
                            property alias player: frame.player
                            SourceFrame { id: frame; visible: false }
                            PreviewSurface { anchors.fill: parent; engine: frame.player }
                            Connections {
                                target: frame.player
                                function onMediaError(message) { root.playbackError = message }
                                function onFrameChanged() {
                                    if (frame.player.hasPreviewFrame) root.playbackError = ""
                                }
                            }
                        }
                        onLoaded: root.beginPreview()
                    }
                    LabelText {
                        anchors.centerIn: parent
                        width: Math.max(0, parent.width - 24)
                        horizontalAlignment: Text.AlignHCenter
                        visible: !root.previewPlayer?.hasPreviewFrame && !root.playbackError
                        text: !root.previewPlayer || root.previewPlayer.preparingTimeline ? "加载中…" : "暂无画面"
                        color: Theme.secondary
                    }
                }
                AntReadOnlyText {
                    objectName: "pendingProposalPlaybackError"
                    visible: !!root.playbackError || !!root.proposal.error
                    Layout.fillWidth: true
                    maximumHeight: 64
                    color: Theme.danger
                    text: root.playbackError || root.proposal.error || ""
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    ActionButton {
                        objectName: "pendingProposalPlay"
                        glyph: root.previewPlayer?.playing ? "" : "editPlay"
                        text: root.previewPlayer?.playing ? "暂停" : "播放"
                        enabled: !!root.previewPlayer && root.previewPlayer.durationMs > 0 && root.pending
                        onClicked: {
                            const player = root.previewPlayer
                            if (player.positionMs >= player.durationMs - 40) player.seek(0)
                            player.playPause()
                        }
                    }
                    AntSlider {
                        objectName: "pendingProposalSeek"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 32
                        from: 0
                        to: Math.max(1, root.previewPlayer?.durationMs || 0)
                        value: root.previewPlayer?.positionMs || 0
                        enabled: !!root.previewPlayer && root.previewPlayer.durationMs > 0 && root.pending
                        onMoved: if (root.previewPlayer) root.previewPlayer.seek(value)
                        Accessible.name: "草稿预览进度"
                    }
                }
                LabelText {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    color: Theme.secondary
                    text: ProposalFormat.time(root.previewPlayer?.positionMs || 0) + " / " +
                          ProposalFormat.time(root.previewPlayer?.durationMs || 0)
                }
            }
            ListView {
                id: changeList
                objectName: "pendingProposalChanges"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 308
                Layout.minimumWidth: 176
                // Stop creating offscreen details after closing; a 100+
                // change review should instantiate only visible rows.
                model: root.visible && root.pending ? root.changes : []
                cacheBuffer: 0
                spacing: 8
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: changeRow
                    required property var modelData
                    required property int index
                    width: changeList.width - 8
                    height: changeContent.implicitHeight + 16
                    radius: Theme.controlRadius
                    color: Theme.inset
                    ColumnLayout {
                        id: changeContent
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            AntReadOnlyText {
                                objectName: "pendingProposalTarget-" + (changeRow.modelData.clipId || "")
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                minimumHeight: 16
                                maximumHeight: 52
                                font.weight: Font.DemiBold
                                text: ProposalFormat.targetLabel(changeRow.modelData)
                            }
                            ActionButton {
                                id: idToggle
                                objectName: "pendingProposalRevealId-" + (changeRow.modelData.clipId || "")
                                Layout.alignment: Qt.AlignTop
                                Layout.minimumWidth: Theme.controlSm
                                visible: !!changeRow.modelData.clipId
                                plain: true
                                checkable: true
                                active: checked
                                text: "ID"
                                Accessible.name: checked ? "隐藏片段 ID" : "显示片段 ID"
                                onToggled: if (checked)
                                    Qt.callLater(() => {
                                        if (!checked || !changeRow.visible) return
                                        const top = changeRow.mapToItem(changeList, 0, 0).y
                                        if (top < 0 || top + changeRow.height > changeList.height)
                                            changeList.positionViewAtIndex(changeRow.index, ListView.Contain)
                                    })
                            }
                        }
                        AntReadOnlyText {
                            id: detail
                            objectName: "pendingProposalChange-" + (changeRow.modelData.clipId || "")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            minimumHeight: 44
                            maximumHeight: 168
                            color: Theme.text
                            text: ProposalFormat.details(changeRow.modelData)
                        }
                        Loader {
                            // Do not instantiate text menus for hidden ids in
                            // every virtualized row. Create this native text
                            // control only on deliberate reveal.
                            active: idToggle.checked && !!changeRow.modelData.clipId
                            visible: active
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: item ? item.implicitHeight : 0
                            sourceComponent: AntReadOnlyText {
                                objectName: "pendingProposalClipId-" + (changeRow.modelData.clipId || "")
                                minimumHeight: 16
                                maximumHeight: 40
                                color: Theme.secondary
                                text: String(changeRow.modelData.clipId)
                            }
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { objectName: "closePendingProposalPreview"; text: "关闭"; onClicked: root.close() }
            ActionButton {
                objectName: "discardPreviewedProposal"
                text: "放弃"
                enabled: root.pending
                onClicked: root.closeIfAccepted(false)
            }
            ActionButton {
                objectName: "applyPreviewedProposal"
                text: "应用"
                primary: true
                primaryColor: Theme.accent
                enabled: root.pending && !root.backend.busy
                onClicked: root.closeIfAccepted(true)
            }
        }
    }
}

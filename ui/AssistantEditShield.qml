import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "JobState.js" as JobState

Item {
    id: root
    required property string projectId
    required property var jobs
    property var editSurfaces: []
    property bool previewReadable: false
    readonly property bool previewAvailable: blocksInput && previewReadable &&
        ["plan", "analyze", "review", "expertReview"].includes(activeJob.stage)
    function coversAll() { return blocksInput && !previewAvailable }
    signal blockedInteraction()
    signal sourceRecognitionRequested()
    signal entryRecognitionRequested(string queueId, var control)
    property var entryRecognitionView: ({})
    readonly property bool entryRecognitionCandidate: studio.sourceRecognitionUiEnabled === false &&
        activeJob.analysisOnly === true && !!activeJob.id && !!activeJob.sourceUnderstandingQueue
    function matchesEntryRecognition(view) {
        return entryRecognitionCandidate && view.projectId === projectId && view.entryQueue === true &&
            view.selectedQueue === true && view.active === true && view.jobId === activeJob.id &&
            view.queueId === activeJob.sourceUnderstandingQueue
    }
    readonly property bool entryRecognitionQueue: matchesEntryRecognition(entryRecognitionView)
    readonly property bool legacyRecognitionQueue: studio.sourceRecognitionUiEnabled &&
        !!activeJob.analysisOnly && typeof activeJob.sourceUnderstandingQueue === "string"
    readonly property bool recognitionQueue: legacyRecognitionQueue || entryRecognitionQueue ||
        (runningEntryRecognition && activeJob.id === runningId)
    property bool runningEntryRecognition: false
    property string observedProject: ""
    property string runningId: ""
    property string confirmationJobId: ""
    readonly property alias interruptConfirmation: confirmation
    property bool blocksInput: false
    property bool succeeded: false
    property real shade: 0
    readonly property var activeJob: jobs.find(j => j.projectId === projectId && j.status === "running" && !j.exportOnly) || ({})
    readonly property bool analyzing: activeJob.stage === "analyze"
    readonly property bool reviewing: ["review", "expertReview"].includes(activeJob.stage)
    readonly property int statusHeight: activity.visible ? activity.height + 7 : 0
    visible: blocksInput || succeeded || shade > 0
    onVisibleChanged: if (visible) blocker.hideTooltip()

    function askToInterrupt() {
        if (!activeJob.id || activeJob.id !== runningId) return
        // Recheck on the action so a just-published entry job cannot slip
        // into the project-wide chat interrupt while its display is refreshing.
        if (entryRecognitionCandidate) {
            const view = studio.sourceRecognitionView()
            if (matchesEntryRecognition(view)) {
                entryRecognitionRequested(view.queueId, recognitionLink)
                return
            }
        }
        if (runningEntryRecognition) return
        confirmationJobId = activeJob.id
        confirmation.open()
    }
    function sync() {
        if (confirmation.visible && activeJob.id !== confirmationJobId) confirmation.close()
        if (observedProject !== projectId) {
            observedProject = projectId
            runningId = ""
            runningEntryRecognition = false
            hold.stop()
            enter.stop()
            fade.stop()
            shade = 0
            succeeded = false
            blocksInput = false
        }
        if (activeJob.id && activeJob.projectId === projectId) {
            // Keep the interrupt action bound to the live job while allowing
            // manual edits. Export needs a stable document until it finishes.
            if (activeJob.filmVersion === 1 && activeJob.stage !== "export") {
                runningId = activeJob.id
                runningEntryRecognition = false
                hold.stop()
                enter.stop()
                fade.stop()
                succeeded = false
                blocksInput = false
                shade = 0
                return
            }
            if (runningId === activeJob.id && blocksInput) {
                if (entryRecognitionQueue) runningEntryRecognition = true
                return
            }
            hold.stop()
            fade.stop()
            runningId = activeJob.id
            runningEntryRecognition = entryRecognitionQueue
            succeeded = false
            blocksInput = true
            if (Theme.reduceMotion) shade = 1
            else enter.restart()
        } else if (runningId) {
            const finished = studio.jobSummaryById(runningId)
            const entryRecognitionFinished = runningEntryRecognition
            runningId = ""
            runningEntryRecognition = false
            blocksInput = false
            enter.stop()
            succeeded = !entryRecognitionFinished && JobState.isEditComplete(finished) && finished.phase !== "未修改时间线" &&
                        (finished.index > 0 || !!finished.outputPath || !!finished.sourcePath)
            if (succeeded) {
                shade = 1
                hold.restart()
            } else dismiss()
        }
    }
    function dismiss() {
        if (Theme.reduceMotion) {
            shade = 0
            blocksInput = false
            succeeded = false
        } else {
            fade.restart()
        }
    }
    onActiveJobChanged: sync()
    onEntryRecognitionQueueChanged: if (entryRecognitionQueue && activeJob.id === runningId)
        runningEntryRecognition = true
    onProjectIdChanged: sync()
    Component.onCompleted: sync()
    NumberAnimation { id: enter; target: root; property: "shade"; to: 1; duration: 130; easing.type: Easing.OutQuad }
    NumberAnimation {
        id: fade
        target: root
        property: "shade"
        to: 0
        duration: 240
        easing.type: Easing.OutCubic
        onFinished: {
            root.blocksInput = false
            root.succeeded = false
        }
    }
    Timer { id: hold; interval: 1000; onTriggered: root.dismiss() }
    Rectangle {
        objectName: "assistantEditShade"
        visible: root.coversAll()
        anchors.fill: parent
        color: Theme.canvas
        opacity: (Theme.dark ? .36 : .32) * root.shade
    }
    MouseArea {
        id: blocker
        // A disabled MouseArea can still block hover through its child handler.
        visible: root.coversAll()
        enabled: visible
        objectName: "assistantEditPointerBlocker"
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        cursorShape: Qt.ForbiddenCursor
        function hideTooltip() { ToolTip.hide() }
        onEntered: hideTooltip()
        onPressed: if (root.runningId) root.blockedInteraction()
        onWheel: event => {
            event.accepted = true
            if (root.runningId) root.blockedInteraction()
        }
        HoverHandler { blocking: true }
    }
    DropArea {
        enabled: root.coversAll()
        anchors.fill: parent
        onDropped: drop => {
            drop.acceptProposedAction()
            if (root.runningId) root.blockedInteraction()
        }
    }
    Instantiator {
        model: root.editSurfaces
        delegate: Item {
            required property var modelData
            parent: modelData
            anchors.fill: parent
            z: 20
            visible: root.previewAvailable && modelData.visible
            Rectangle { anchors.fill: parent; color: Theme.canvas; opacity: (Theme.dark ? .36 : .32) * root.shade }
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                hoverEnabled: true
                cursorShape: Qt.ForbiddenCursor
                onEntered: blocker.hideTooltip()
                onPressed: root.blockedInteraction()
                onWheel: event => event.accepted = true
                HoverHandler { blocking: true }
            }
            DropArea {
                anchors.fill: parent
                onDropped: drop => {
                    drop.acceptProposedAction()
                    root.blockedInteraction()
                }
            }
        }
    }
    Rectangle {
        id: activity
        objectName: "assistantEditStatus"
        visible: !!root.runningId || root.succeeded
        opacity: root.shade
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: 5
        anchors.topMargin: 4
        width: Math.min(310, parent.width - 10)
        height: 40
        radius: Theme.controlRadius
        color: Theme.raised
        border.color: root.succeeded ? Theme.success : Theme.line

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 9
            anchors.rightMargin: 7
            anchors.bottomMargin: 2
            spacing: 7
            ThemedIcon {
                Layout.preferredWidth: 15
                Layout.preferredHeight: 15
                color: root.succeeded ? Theme.success : Theme.accent
                source: (root.succeeded || root.reviewing) ? "icons/editCheckCircle.svg"
                    : root.analyzing ? "icons/editFilm.svg" : "icons/editAssist.svg"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                LabelText {
                    objectName: "assistantStageTitle"
                    Layout.fillWidth: true
                    text: root.succeeded ? "剪辑已完成" : root.reviewing ? "正在审片"
                        : root.recognitionQueue ? "正在识别素材" : root.analyzing ? "正在分析画面" : "AI 正在剪辑"
                    color: root.succeeded ? Theme.success : Theme.text
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }
                LabelText {
                    visible: !!root.runningId
                    Layout.fillWidth: true
                    text: (root.entryRecognitionQueue || root.runningEntryRecognition) ? "仅识别本批" :
                        root.activeJob.phase || "正在处理剪辑任务"
                    textFormat: Text.PlainText
                    font.pixelSize: 10
                    color: Theme.secondary
                }
            }
            ActionButton {
                objectName: "assistantInterrupt"
                visible: !!root.runningId && !root.recognitionQueue
                text: "中断"
                plain: true
                implicitHeight: Theme.controlSm
                onClicked: root.askToInterrupt()
            }
            ActionButton {
                id: recognitionLink
                objectName: root.entryRecognitionQueue ? "selectedRecognitionActiveOpen" : "sourceRecognitionActiveOpen"
                visible: !!root.runningId && (root.legacyRecognitionQueue || root.entryRecognitionQueue)
                text: "查看"
                plain: true
                onClicked: {
                    if (root.entryRecognitionQueue) root.entryRecognitionRequested(root.entryRecognitionView.queueId, recognitionLink)
                    else if (root.legacyRecognitionQueue) root.sourceRecognitionRequested()
                }
            }
        }
        AntProgressBar {
            visible: !!root.runningId
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 7
            anchors.rightMargin: 7
            anchors.bottomMargin: 2
            height: 2
            value: root.activeJob.progress || 0
            indeterminate: root.activeJob.stage === "plan" || root.analyzing || root.reviewing
        }
    }
    AntDialog {
        id: confirmation
        objectName: "assistantInterruptConfirm"
        anchors.centerIn: Overlay.overlay
        modal: true
        dim: false
        closePolicy: Popup.CloseOnEscape
        width: Math.min(355, root.width)
        title: "中断这轮剪辑？"
        onOpened: continueEditing.forceActiveFocus()
        onAccepted: {
            if (root.activeJob.id === root.confirmationJobId && root.projectId === studio.project.id)
                studio.stopTask()
        }
        contentItem: LabelText {
            text: "已完成的修改将保留。"
            color: Theme.secondary
            elide: Text.ElideNone
            wrapMode: Text.Wrap
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            ActionButton {
                id: continueEditing
                objectName: "assistantContinueEditing"
                Layout.bottomMargin: 10
                text: "继续剪辑"
                onClicked: confirmation.reject()
            }
            ActionButton {
                objectName: "confirmAssistantInterrupt"
                Layout.rightMargin: 16
                Layout.bottomMargin: 10
                text: "确认中断"
                primary: true
                primaryColor: Theme.danger
                onClicked: confirmation.accept()
            }
        }
    }
}

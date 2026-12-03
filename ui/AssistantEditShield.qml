import QtQuick
import Ant.Media 1.0

Item {
    id: root
    required property string projectId
    required property var jobs
    required property var clips
    required property var assets
    property string observedProject: ""
    property string runningId: ""
    property bool blocksInput: false
    property bool succeeded: false
    property real shade: 0
    readonly property var activeJob: jobs.find(j => j.projectId === projectId && j.status === "running") || ({})
    readonly property var scanRanges: {
        const assetId = activeJob.stage === "analyze" ? activeJob.analysisAssetId : ""
        if (!assetId || !assets.some(asset => asset.id === assetId && asset.kind === "video" && !asset.missing)) return []
        return clips.filter(c => c.assetId === assetId && c.track === "video" && !c.disabled
                            && (c.opacity ?? 1) > 0 && c.durationMs > 0)
            .map(c => ({start: c.startMs, length: c.durationMs})).sort((a, b) => a.start - b.start)
    }
    readonly property string scanKey: scanRanges.length ? activeJob.id + ":" + activeJob.analysisAssetId + ":"
        + scanRanges.map(range => range.start + "+" + range.length).join(",") : ""
    readonly property int scanDuration: scanRanges.reduce((sum, range) => sum + range.length, 0)
    property double scanStarted: 0
    property bool scanning: false
    property real scanPosition: 0
    visible: blocksInput

    function showScanFrame() {
        if (!scanDuration || media.playing) return
        let offset = Theme.reduceMotion ? 0 : (Date.now() - scanStarted) % scanDuration
        scanPosition = offset / scanDuration
        for (const range of scanRanges) {
            if (offset < range.length) {
                media.hoverPreview(range.start + offset)
                break
            }
            offset -= range.length
        }
    }
    onScanKeyChanged: {
        if (scanning) media.clearHoverPreview()
        scanning = !!scanKey
        if (scanning) {
            if (media.playing) media.playPause()
            scanStarted = Date.now()
            showScanFrame()
        }
    }
    Timer {
        running: root.scanning && root.visible && !Theme.reduceMotion
        interval: 58
        repeat: true
        onTriggered: root.showScanFrame()
    }
    Component.onDestruction: if (scanning && media) media.clearHoverPreview()

    function sync() {
        if (observedProject !== projectId) {
            observedProject = projectId
            runningId = ""
            hold.stop()
            enter.stop()
            fade.stop()
            reminder.stop()
            shade = 0
            succeeded = false
            blocksInput = false
        }
        if (activeJob.id && activeJob.projectId === projectId) {
            if (runningId === activeJob.id) return
            hold.stop()
            fade.stop()
            reminder.stop()
            runningId = activeJob.id
            succeeded = false
            blocksInput = true
            if (Theme.reduceMotion) shade = 1
            else enter.restart()
        } else if (runningId) {
            const finished = jobs.find(j => j.id === runningId && j.projectId === projectId)
            runningId = ""
            reminder.stop()
            enter.stop()
            succeeded = finished?.status === "completed" && finished.phase !== "未修改时间线" &&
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
    Timer { id: reminder; interval: 950 }
    Rectangle {
        anchors.fill: parent
        color: Theme.canvas
        opacity: .60 * root.shade
    }
    MouseArea {
        id: blocker
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        cursorShape: Qt.ArrowCursor
        function notify(x, y) {
            if (!root.runningId) return
            attempt.x = Math.max(8, Math.min(root.width - attempt.width - 8, x + 12))
            attempt.y = Math.max(8, Math.min(root.height - attempt.height - 8, y + 14))
            reminder.restart()
        }
        onPressed: event => notify(event.x, event.y)
        onWheel: event => { event.accepted = true; notify(event.x, event.y) }
    }
    DropArea {
        anchors.fill: parent
        onEntered: drag => blocker.notify(drag.x, drag.y)
        onDropped: drop => { drop.acceptProposedAction(); blocker.notify(drop.x, drop.y) }
    }
    Rectangle {
        id: scanCard
        objectName: "visualAnalysisScan"
        visible: root.scanning
        opacity: root.shade
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: 16
        anchors.topMargin: 60
        width: Math.min(292, parent.width * .46)
        height: 42 + viewport.height
        radius: 10
        color: Theme.raised
        border.color: Theme.strongLine
        Accessible.role: Accessible.StaticText
        Accessible.name: "画面分析的静音预览"
        Rectangle {
            id: viewport
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 8
            height: width * 9 / 16
            radius: 5
            color: Theme.inset
            clip: true
            PreviewSurface {
                anchors.fill: parent
                engine: media
                visible: media.hoverPositionMs >= 0
            }
            Repeater {
                model: [ [0,0], [1,0], [0,1], [1,1] ]
                Item {
                    required property var modelData
                    x: modelData[0] ? viewport.width - width - 9 : 9
                    y: modelData[1] ? viewport.height - height - 9 : 9
                    width: 12
                    height: 12
                    Rectangle { width: parent.width; height: 2; y: parent.modelData[1] ? parent.height - height : 0; color: Theme.focus }
                    Rectangle { width: 2; height: parent.height; x: parent.modelData[0] ? parent.width - width : 0; color: Theme.focus }
                }
            }
            Item {
                id: scanLine
                property real progress: .5
                x: 9
                y: 9 + (viewport.height - 26) * progress
                width: parent.width - 18
                height: 7
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0; color: "transparent" }
                        GradientStop { position: 1; color: Theme.focus }
                    }
                    opacity: .38
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.focus }
                SequentialAnimation on progress {
                    running: scanCard.visible && root.visible && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 0; to: 1; duration: 1600; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1; to: 0; duration: 1600; easing.type: Easing.InOutSine }
                }
            }
        }
        ThemedIcon {
            id: scanIcon
            x: 10
            anchors.top: viewport.bottom
            anchors.topMargin: 10
            width: 14; height: 14
            color: Theme.accent
            source: "icons/editFilm.svg"
        }
        LabelText {
            anchors.left: scanIcon.right
            anchors.leftMargin: 6
            anchors.verticalCenter: scanIcon.verticalCenter
            text: "静音预览"
            color: Theme.secondary
            font.pixelSize: 11
        }
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: scanIcon.verticalCenter
            width: Math.min(58, parent.width * .25)
            height: 3
            radius: 2
            color: Theme.line
            Rectangle {
                height: parent.height
                width: Math.min(parent.width, Math.max(4, parent.width * root.scanPosition))
                radius: 2
                color: Theme.accent
            }
        }
    }
    Rectangle {
        id: attempt
        objectName: "assistantEditReminder"
        visible: reminder.running
        width: note.implicitWidth + 20
        height: 28
        color: Theme.primary
        radius: 8
        LabelText {
            id: note
            anchors.centerIn: parent
            text: "AI 正在操作"
            color: Theme.inverseText
        }
    }
    Rectangle {
        objectName: "assistantEditStatus"
        visible: !!root.runningId || root.succeeded
        opacity: root.shade
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 14
        width: Math.min(parent.width - 24, status.implicitWidth + 44)
        height: 34
        color: Theme.raised
        border.color: root.succeeded ? Theme.success : Theme.strongLine
        radius: 10
        Accessible.role: Accessible.StaticText
        Accessible.name: status.text
        LabelText {
            id: status
            anchors.fill: parent
            anchors.leftMargin: root.succeeded ? 30 : 10
            anchors.rightMargin: 10
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: root.succeeded ? "操作成功完成" : (root.activeJob.phase || "AI 正在操作")
            color: root.succeeded ? Theme.success : Theme.text
        }
        ThemedIcon {
            visible: root.succeeded
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            color: Theme.success
            source: "icons/editCheckCircle.svg"
        }
        Rectangle {
            visible: !!root.runningId
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.leftMargin: 7
            anchors.bottomMargin: 3
            width: Math.max(0, parent.width - 14) * Math.min(1, root.activeJob.progress || 0)
            height: 2
            radius: 1
            color: Theme.accent
        }
    }
}

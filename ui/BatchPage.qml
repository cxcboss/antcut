import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "JobState.js" as JobState

ListView {
    id: page
    required property var host
    objectName: "sessionBatchList"
    readonly property string pageKind: "批量任务"
    property var current: ({})
    property var rows: []
    function refresh() { rows = visible ? studio.sessionBatches() : [] }
    onVisibleChanged: refresh()
    Connections {
        target: studio
        enabled: page.visible
        function onJobsChanged() { page.refresh() }
    }
    readonly property var groups: {
        const batches = new Map()
        for (const job of rows) {
            if (!batches.has(job.batchId))
                batches.set(job.batchId, {id: job.batchId, batchId: job.batchId, items: []})
            batches.get(job.batchId).items.push(job)
        }
        return Array.from(batches.values())
    }
    clip: true
    spacing: 8
    model: groups
    ScrollBar.vertical: ScrollBar {}
    LabelText {
        anchors.centerIn: parent
        visible: !page.count
        text: "暂无批量任务"
        color: Theme.secondary
    }
    delegate: Panel {
        id: batch
        required property var modelData
        width: page.width - 12
        height: summary.implicitHeight + 24
        readonly property var jobs: modelData.items
        RowLayout {
            id: summary
            anchors.centerIn: parent
            width: parent.width - 24
            spacing: 8
            LabelText {
                Layout.fillWidth: true
                text: batch.jobs[0].prompt || batch.jobs[0].name || "批量剪辑"
                font.weight: Font.DemiBold
            }
            LabelText {
                text: batch.jobs.filter(j => JobState.isEditComplete(j)).length + " / " + batch.jobs.length + " 完成"
                color: Theme.secondary
            }
            ActionButton {
                text: "详情"
                onClicked: {
                    page.current = {id: batch.modelData.id}
                    details.open()
                }
            }
        }
    }
    AntDialog {
        id: details
        title: "批量任务"
        anchors.centerIn: Overlay.overlay
        modal: true
        standardButtons: Dialog.Close
        width: Math.min(880, page.Window.window.width - 48)
        height: Math.min(600, page.Window.window.height - 48)
        contentItem: Loader {
            active: details.visible
            sourceComponent: RowLayout {
                ListView {
                    id: items
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    model: page.groups.find(g => g.id === page.current.id)?.items || []
                    clip: true
                    spacing: 8
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ColumnLayout {
                        required property var modelData
                        width: items.width - 12
                        RowLayout {
                            LabelText { text: modelData.name || "任务"; Layout.fillWidth: true }
                            JobStatusLabel { job: modelData }
                        }
                        AntProgressBar {
                            visible: JobState.showEditProgress(modelData)
                            value: modelData.progress > 1 ? modelData.progress/100 : modelData.progress || 0
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            LabelText { text: JobState.detail(modelData); Layout.fillWidth: true; color: Theme.secondary }
                            ActionButton {
                                visible: ["failed","error","cancelled","stopped","canceled","paused"].includes(modelData.status)
                                text: modelData.status === "paused" ? "恢复" : "重试"
                                onClicked: studio.retryJob(modelData.id)
                            }
                            ActionButton {
                                visible: ["pending","queued","running"].includes(modelData.status)
                                text: "取消"
                                onClicked: studio.cancelJob(modelData.id)
                            }
                            ActionButton {
                                visible: !!modelData.outputPath
                                text: "显示文件"
                                onClicked: studio.showFile(modelData.outputPath)
                            }
                            ActionButton {
                                visible: !!modelData.projectId
                                text: "打开草稿"
                                onClicked: {
                                    details.close()
                                    studio.openProjectFromLibrary(modelData.projectId)
                                }
                            }
                        }
                    }
                }
                LibraryDetails {
                    Layout.preferredWidth: Math.min(320,details.width * .38)
                    Layout.fillHeight: true
                    host: page.host
                    manager: page
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Panel {
    id: root
    required property var host
    required property var manager
    property bool batch: manager.pageKind === "批量任务"
    property var selection: batch ? (manager.groups.find(g => g.id === manager.current.id) || manager.groups[0] || {}) : (studio.memories.find(m => m.id === manager.current.id) || studio.memories[0] || {})
    property var jobs: batch ? (selection.items || []) : []
    property var job: jobs[0] || ({})
    readonly property bool sharedBatch: batch && !!selection.batchId
    property var batchMessages: sharedBatch ? studio.messages.filter(m => m.batchId === selection.batchId).slice(-3) : []
    function sendBatch() {
        if (!batchText.text.trim())
            return
        studio.sendToBatch(selection.batchId, batchText.text)
        batchText.clear()
    }
    function directory(path) {
        let p = (path || "").split("/")
        p.pop()
        return p.join("/")
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 13
        spacing: 10
        LabelText {
            text: root.batch ? (root.sharedBatch ? "批量任务详情" : "任务详情") : "记忆详情"
            font.weight: Font.DemiBold
        }
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.line
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 12
                AntReadOnlyText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    maximumHeight: 132
                    font.weight: Font.DemiBold
                    text: root.selection.id ? (root.sharedBatch ? root.jobs.length + " 个任务" : root.batch ? root.job.name || "剪辑任务" : root.selection.text || "") : "暂无详情"
                }
                Repeater {
                    model: !root.selection.id ? [] : root.batch ? [["剪辑要求", root.job.prompt || root.job.instruction || root.job.request || ""], ["写法与节奏", (root.job.style || {}).name], ["配音风格", (root.job.style || {}).voice], ["来源文件夹", root.directory(root.job.sourcePath)], ["导出位置", root.directory(root.job.outputPath) || studio.outputDirectory], ["创建时间", root.job.createdAt ? Qt.formatDateTime(new Date(root.job.createdAt), "yyyy-MM-dd hh:mm") : ""]] : [["适用范围", root.selection.scope === "global" ? "所有项目" : (studio.projects.find(p => p.id === root.selection.scope) || {}).name || "项目"], ["来源", root.selection.source], ["最近更新", root.selection.updatedAt ? Qt.formatDateTime(new Date(root.selection.updatedAt), "yyyy-MM-dd hh:mm") : ""]]
                    ColumnLayout {
                        required property var modelData
                        visible: modelData[1] !== undefined && modelData[1] !== null && String(modelData[1]).length > 0
                        Layout.fillWidth: true
                        spacing: 3
                        LabelText {
                            text: modelData[0]
                            font.pixelSize: 11
                            color: Theme.secondary
                        }
                        AntReadOnlyText {
                            text: String(modelData[1] ?? "")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        }
                    }
                }
                Repeater {
                    model: !root.batch ? (root.selection.prior || []).slice().reverse() : []
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 3
                        LabelText {
                            text: "整理前  ·  " + modelData.source
                            font.pixelSize: 11
                            color: Theme.secondary
                        }
                        AntReadOnlyText {
                            text: modelData.text || ""
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        }
                    }
                }
            }
        }
        RowLayout {
            visible: !root.batch && !!root.selection.id
            ActionButton {
                text: "编辑"
                onClicked: root.manager.edit(root.selection)
            }
            ActionButton {
                text: "忘记"
                onClicked: root.manager.erase(root.selection)
            }
        }
        LabelText {
            visible: root.sharedBatch
            text: "向这批任务发消息"
            font.weight: Font.DemiBold
        }
        Repeater {
            model: root.batch ? root.batchMessages : []
            RowLayout {
                required property var modelData
                Layout.fillWidth: true
                LabelText {
                    Layout.fillWidth: true
                    text: modelData.text
                    ToolTip.text: modelData.text
                }
                LabelText {
                    font.pixelSize: 10
                    text: ({
                            "queued": "已排队",
                            "pending": "待处理",
                            "steering": "引导中",
                            "received": "已接收",
                            "done": "已完成",
                            "running": "处理中"
                        })[modelData.status] || ""
                }
                ActionButton {
                    visible: modelData.status === "queued"
                    text: "立即引导"
                    onClicked: studio.steer(modelData.id)
                }
            }
        }
        AntTextArea {
            id: batchText
            Keys.onReturnPressed: e => {
                if (e.modifiers & Qt.ShiftModifier)
                    e.accepted = false
                else
                    root.sendBatch()
            }
            visible: root.sharedBatch
            Layout.fillWidth: true
            Layout.preferredHeight: 62
            color: Theme.text
            placeholderTextColor: Theme.muted
            placeholderText: "补充剪辑要求…"
            wrapMode: TextEdit.Wrap
            selectByMouse: true
            font.pixelSize: 12
        }
        RowLayout {
            visible: root.sharedBatch
            Layout.fillWidth: true
            ActionButton {
                text: root.jobs.some(j => ["queued", "running"].includes(j.status)) ? "暂停本批" : "恢复本批"
                visible: root.jobs.some(j => ["queued", "running", "paused"].includes(j.status))
                onClicked: if (root.jobs.some(j => ["queued", "running"].includes(j.status)))
                    studio.pauseBatch(root.selection.id)
                else
                    studio.resumeBatch(root.selection.id)
            }
            Item {
                Layout.fillWidth: true
            }
            ActionButton {
                primary: true
                text: "发送"
                enabled: batchText.text.trim().length > 0
                onClicked: root.sendBatch()
            }
        }
    }
}

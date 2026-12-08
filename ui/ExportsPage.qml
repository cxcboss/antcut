import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page
    objectName: "libraryExports"
    required property var host
    spacing: 10
    readonly property var rows: studio.exportTasks.slice().sort((a, b) =>
        Number(!["running", "queued"].includes(a.status)) - Number(!["running", "queued"].includes(b.status)))
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            LabelText {
                text: "默认导出位置"
                font.weight: Font.DemiBold
            }
            LabelText {
                Layout.fillWidth: true
                text: studio.outputDirectory || "项目或素材的默认位置"
                color: Theme.secondary
                font.pixelSize: 11
                ToolTip.text: text
                ToolTip.visible: pathHover.hovered && truncated
                HoverHandler { id: pathHover }
            }
        }
        ActionButton {
            text: "恢复默认"
            visible: !!studio.outputDirectory
            plain: true
            onClicked: studio.outputDirectory = ""
        }
        ActionButton {
            objectName: "chooseExportDirectory"
            text: "选择位置…"
            glyph: "homeFolder"
            onClicked: page.host.selectOutputDirectory()
        }
    }
    ListView {
        id: exportList
        objectName: "libraryExportList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        model: page.rows
        clip: true
        spacing: 6
        ScrollBar.vertical: ScrollBar {}
        LabelText {
            anchors.centerIn: parent
            visible: !exportList.count
            text: "暂无导出任务"
            color: Theme.secondary
        }
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property bool completed: modelData.status === "completed"
            readonly property bool running: modelData.status === "running"
            readonly property string stateText: ({running:"正在导出", queued:"等待导出", completed:"已导出",
                                                   paused:"已暂停", cancelled:"已取消", failed:"导出失败"})[modelData.status] || ""
            width: exportList.width - 5
            height: entry.implicitHeight + 18
            color: Theme.inset
            border.color: Theme.line
            radius: 7
            RowLayout {
                id: entry
                x: 9
                y: 9
                width: parent.width - 18
                spacing: 7
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    LabelText {
                        text: row.modelData.name || "视频"
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                    }
                    LabelText {
                        Layout.fillWidth: true
                        color: row.modelData.status === "failed" ? Theme.danger : Theme.secondary
                        font.pixelSize: 11
                        text: row.modelData.error || (row.modelData.path || row.stateText)
                    }
                    AntProgressBar {
                        visible: row.running
                        Layout.fillWidth: true
                        value: row.modelData.progress || 0
                    }
                }
                LabelText {
                    text: row.running ? Math.round((row.modelData.progress || 0) * 100) + "%" : row.stateText
                    color: Theme.secondary
                    font.pixelSize: 11
                }
                ActionButton {
                    objectName: "checkExport-" + row.modelData.id
                    visible: row.completed && !!row.modelData.path
                    text: "成品质检"
                    onClicked: page.host.showExportQuality(row.modelData)
                }
                ActionButton {
                    objectName: "revealExport-" + row.modelData.id
                    visible: row.completed
                    text: "打开位置"
                    glyph: "homeFolder"
                    onClicked: studio.showFile(row.modelData.path)
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page
    objectName: "libraryExports"
    required property var host
    spacing: 8
    readonly property bool compact: width < 570
    readonly property int actionColumns: width < 310 ? 2 : 3
    property var records: studio.sessionExports()
    Connections {
        target: studio
        function onExportsChanged() { page.records = studio.sessionExports() }
    }
    readonly property var rows: records.slice().sort((a, b) =>
        Number(!["running", "queued"].includes(a.status)) - Number(!["running", "queued"].includes(b.status)))
    GridLayout {
        columns: page.compact ? 2 : 3
        Layout.fillWidth: true
        columnSpacing: 8
        rowSpacing: 4
        ColumnLayout {
            Layout.columnSpan: page.compact ? 2 : 1
            Layout.minimumWidth: 0
            Layout.fillWidth: true
            spacing: 4
            LabelText {
                text: "默认导出位置"
                font.weight: Font.DemiBold
            }
            AntReadOnlyText {
                objectName: "exportDefaultPath"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: studio.outputDirectory || "项目或素材的默认位置"
                color: Theme.secondary
                maximumHeight: 40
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
        boundsBehavior: Flickable.StopAtBounds
        spacing: 8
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
            height: entry.implicitHeight + 16
            color: Theme.inset
            border.color: Theme.line
            radius: 7
            GridLayout {
                id: entry
                columns: page.compact ? page.actionColumns : 4
                x: 8
                y: 8
                width: parent.width - 16
                columnSpacing: 8
                rowSpacing: 4
                ColumnLayout {
                    Layout.columnSpan: page.compact ? entry.columns : 1
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                    spacing: 4
                    LabelText {
                        text: row.modelData.name || "视频"
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                    }
                    AntReadOnlyText {
                        objectName: "exportDetail-" + row.modelData.id
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        color: row.modelData.status === "failed" ? Theme.danger : Theme.secondary
                        maximumHeight: 56
                        text: row.modelData.error || (row.modelData.path || row.stateText)
                    }
                    AntProgressBar {
                        visible: row.running
                        Layout.fillWidth: true
                        value: row.modelData.progress || 0
                    }
                }
                LabelText {
                    Layout.columnSpan: page.compact && entry.columns === 2 ? 2 : 1
                    Layout.fillWidth: page.compact
                    Layout.minimumWidth: 0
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

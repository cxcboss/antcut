import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

ColumnLayout {
    id: root
    property string projectId
    readonly property var rows: studio.importActivity.filter(r => r.projectId === projectId)
    readonly property var pending: rows.filter(r => r.stage === "scan" || r.stage === "read")
    readonly property var row: pending.length ? pending[0] : rows[rows.length-1] || ({})
    readonly property string message: {
        if (row.stage === "scan") return "正在查找素材…"
        if (row.stage === "read") return "读取素材 " + row.completed + " / " + row.total
        if (row.stage === "saved") return "已导入 " + row.count + " 项" + (row.skipped ? "，跳过 " + row.skipped + " 项" : "")
        if (row.stage === "failed") return "导入失败"
        return ""
    }
    signal locate(string assetId)
    objectName: "importFeedback"
    visible: rows.length > 0
    spacing: 2
    RowLayout {
        Layout.fillWidth: true
        LabelText {
            Layout.fillWidth: true
            Layout.minimumWidth: 1
            text: root.message
            Accessible.name: text
            font.weight: Font.DemiBold
            color: root.row.stage === "failed" ? Theme.danger : Theme.text
            font.pixelSize: 11
        }
        LabelText {
            visible: root.pending.length > 1
            text: root.pending.length + " 批"
            color: Theme.secondary; font.pixelSize: 11
        }
        ActionButton {
            visible: root.row.stage === "saved" && !!root.row.assetId
            implicitHeight: Theme.controlSm
            plain: true; text: "定位"
            hint: "定位刚导入的素材"
            onClicked: root.locate(root.row.assetId)
        }
    }
    LabelText {
        Layout.fillWidth: true
        text: root.row.detail || root.row.name || ""
        visible: !!text
        font.pixelSize: 11; color: Theme.secondary
        ToolTip.text: text
        ToolTip.visible: detailsHover.hovered && truncated
        HoverHandler { id: detailsHover }
    }
    AntProgressBar {
        Layout.fillWidth: true
        visible: root.pending.length > 0
        indeterminate: root.row.stage === "scan" || !root.row.total
        value: root.row.total ? root.row.completed / root.row.total : 0
    }
}

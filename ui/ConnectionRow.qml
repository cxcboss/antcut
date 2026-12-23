import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: row
    required property var modelData
    signal editRequested(var record)
    readonly property string video: studio.videoRoute(modelData.kind || "", modelData.endpoint || "", modelData.model || "")
    readonly property string method: video === "openai_video" ? "OpenAI · 视频理解" : ({local:"本机处理", api:"Chat Completions", codex:"Codex 官方登录",
                                       gemini:"Google Antigravity", fish:"Fish Audio 配音", azure:"Azure Speech 配音"})[modelData.kind] || ""
    width: ListView.view.width - 4
    height: body.implicitHeight + 22
    color: Theme.raised
    radius: 8
    border.color: Theme.line
    RowLayout {
        id: body
        anchors.centerIn: parent
        width: parent.width - 24
        spacing: 10
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            LabelText {
                objectName: "connectionRowName"
                Layout.fillWidth: true
                text: String(row.modelData?.name || row.modelData?.id || "")
                font.weight: Font.DemiBold
                font.pixelSize: 14
            }
            LabelText {
                Layout.fillWidth: true
                text: [row.method, row.modelData.endpoint,
                       row.video === "codex_video" ? "视频理解" : row.video ? "" : row.modelData.visionModel ? "视觉 · " + row.modelData.visionModel : ""].filter(Boolean).join("  ·  ")
                color: Theme.secondary
                font.pixelSize: 12
                ToolTip.text: text
                ToolTip.visible: detailHover.hovered && truncated
                HoverHandler { id: detailHover }
            }
        }
        ActionButton {
            objectName: "edit_" + row.modelData.id
            visible: row.modelData.kind !== "local"
            text: "编辑"
            onClicked: row.editRequested(row.modelData)
        }
    }
}

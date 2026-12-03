import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: row
    required property var modelData
    signal editRequested(var record)
    signal modelsRequested(string id)
    signal deleteRequested(var record)
    readonly property bool selected: modelData.id === studio.activeConnectionId
    readonly property bool login: ["codex", "gemini"].includes(modelData.kind)
    readonly property string method: ({local:"本机处理", api:"Chat Completions", codex:"Codex 官方登录",
                                       gemini:"Google Antigravity", fish:"Fish Audio 配音", azure:"Azure Speech 配音"})[modelData.kind] || ""
    width: ListView.view.width - 10
    height: body.implicitHeight + 26
    color: Theme.raised
    radius: 8
    border.color: Theme.line
    ColumnLayout {
        id: body
        x: 14; y: 13
        width: parent.width - 28
        spacing: 7
        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                spacing: 4
                LabelText { Layout.fillWidth: true; text: row.modelData.name; font.weight: Font.DemiBold; font.pixelSize: 14 }
                LabelText {
                    Layout.fillWidth: true
                    text: [row.method, row.modelData.model, row.modelData.endpoint].filter(Boolean).join("  ·  ")
                    color: Theme.secondary; font.pixelSize: 12
                    ToolTip.text: text
                    ToolTip.visible: detailHover.hovered && truncated
                    HoverHandler { id: detailHover }
                }
            }
            LabelText {
                visible: row.selected
                text: "当前使用"
                color: Theme.secondary
                font.pixelSize: 12
            }
            ActionButton {
                objectName: "select_" + row.modelData.id
                visible: !row.selected && !["fish", "azure"].includes(row.modelData.kind)
                text: "选用"
                onClicked: studio.activeConnectionId = row.modelData.id
            }
            ActionButton {
                objectName: "models_" + row.modelData.id
                visible: ["api", "codex", "gemini"].includes(row.modelData.kind)
                text: "模型…"
                onClicked: row.modelsRequested(row.modelData.id)
            }
            ActionButton {
                objectName: "test_" + row.modelData.id
                text: studio.testingConnections.includes(row.modelData.id) ? "测试中…" : "测试"
                enabled: !studio.testingConnections.includes(row.modelData.id)
                hint: "测试此连接"
                onClicked: studio.testConnection(row.modelData.id)
            }
            ActionButton {
                objectName: "auth_" + row.modelData.id
                visible: row.login; text: "登录"
                onClicked: studio.authorizeConnection(row.modelData.id)
            }
            ActionButton {
                visible: row.modelData.kind !== "local"
                glyph: "homeMore"; plain: true; hint: "连接操作"
                onClicked: more.popup()
                AntMenu {
                    id: more
                    AntMenuItem { objectName: "edit_" + row.modelData.id; text: "编辑连接"; onTriggered: row.editRequested(row.modelData) }
                    AntMenuItem { visible: !row.modelData.builtIn; height: visible ? implicitHeight : 0; text: "删除连接"; onTriggered: row.deleteRequested(row.modelData) }
                }
            }
        }
        LabelText {
            visible: row.modelData.kind === "api"
            Layout.fillWidth: true
            text: row.modelData.visionModel ? "视觉模型 · " + row.modelData.visionModel :
                studio.loadingModelConnections.includes(row.modelData.id) ? "正在检测视觉模型…" :
                row.modelData.visionAuto === false ? "视觉自动检测已关闭" : "暂无已确认的视觉模型"
            color: Theme.secondary
            font.pixelSize: 12
        }
        LabelText {
            visible: !!row.modelData.lastTest
            Layout.fillWidth: true
            text: row.modelData.lastError ? "上次测试失败 · " + row.modelData.lastError : "上次测试通过"
            wrapMode: Text.Wrap
            color: row.modelData.lastError ? Theme.danger : Theme.secondary
            font.pixelSize: 12
        }
    }
}

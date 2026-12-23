import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

AntDialog {
    id: sheet
    objectName: "connectionModelSelection"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(510, parent ? parent.width - 36 : 510)
    modal: true
    title: (connection.name || "连接") + " · 模型"
    property string connectionId: ""
    property var picked: []
    readonly property var connection: studio.connections.find(row => row.id === connectionId) || ({})
    readonly property bool loading: studio.loadingModelConnections.includes(connectionId)
    readonly property bool canFetch: ["api", "codex"].includes(connection.kind)
    readonly property var available: Array.from(new Set(picked.concat(connection.model || [],
        connection.recentModels || [], connection.models || []))).filter(id => !!id)
    function show(id) {
        connectionId = id
        picked = (connection.savedModels || []).slice()
        filter.text = ""
        manual.text = ""
        results.positionViewAtBeginning()
        open()
        if (canFetch && !(connection.models || []).length)
            studio.refreshChatModels(id)
    }
    function toggle(id) {
        picked = picked.includes(id) ? picked.filter(model => model !== id) : picked.concat(id)
    }
    function addManual() {
        const id = manual.text.trim()
        if (!id) return
        if (!picked.includes(id)) picked = picked.concat(id)
        filter.text = ""
        manual.clear()
        results.positionViewAtBeginning()
    }

    contentItem: ColumnLayout {
        spacing: 9
        RowLayout {
            Layout.fillWidth: true
            AntField {
                id: filter
                objectName: "filterConnectionModels"
                Layout.fillWidth: true
                placeholderText: "搜索模型"
                Accessible.name: "搜索模型"
            }
            ActionButton {
                objectName: "refreshConnectionModels"
                visible: sheet.canFetch
                enabled: !sheet.loading
                text: sheet.loading ? "读取中…" : "获取模型"
                onClicked: studio.refreshChatModels(sheet.connectionId)
            }
        }
        LabelText {
            visible: !!sheet.connection.catalogError
            Layout.fillWidth: true
            text: sheet.connection.catalogError || ""
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: Theme.secondary
        }
        ListView {
            id: results
            objectName: "connectionModelList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(300, Math.max(140, (sheet.parent ? sheet.parent.height : 640) - 255))
            clip: true
            spacing: 1
            model: sheet.available.filter(id => id.toLowerCase().includes(filter.text.trim().toLowerCase()))
            ScrollBar.vertical: ScrollBar {}
            delegate: AntCheckBox {
                required property string modelData
                objectName: "pickModel-" + modelData
                width: results.width - 12
                text: modelData + (studio.videoRoute(sheet.connection.kind || "", sheet.connection.endpoint || "", modelData)
                    ? "  ·  视频理解" : (sheet.connection.visionModels || []).includes(modelData) ? "  ·  支持图片" : "")
                checked: sheet.picked.includes(modelData)
                onToggled: sheet.toggle(modelData)
            }
            LabelText {
                anchors.centerIn: parent
                visible: results.count === 0
                text: sheet.loading ? "正在获取模型…" : filter.text ? "没有匹配的模型" : "暂无模型，可手动添加"
                color: Theme.secondary
            }
        }
        RowLayout {
            Layout.fillWidth: true
            AntField {
                id: manual
                objectName: "addManualModelId"
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: "手动输入模型 ID"
                onAccepted: sheet.addManual()
            }
            ActionButton {
                objectName: "addManualModel"
                text: "添加"
                enabled: !!manual.text.trim()
                onClicked: sheet.addManual()
            }
        }
    }
    footer: RowLayout {
        spacing: 8
        LabelText {
            Layout.leftMargin: 20
            Layout.bottomMargin: 16
            text: "已选 " + sheet.picked.length + " 个模型"
            color: Theme.secondary
        }
        Item { Layout.fillWidth: true }
        ActionButton { text: "取消"; Layout.bottomMargin: 16; onClicked: sheet.reject() }
        ActionButton {
            objectName: "saveSelectedModels"
            text: "保存"
            primary: true
            Layout.rightMargin: 20
            Layout.bottomMargin: 16
            onClicked: {
                sheet.addManual()
                if (studio.saveChatModels(sheet.connectionId, sheet.picked)) sheet.accept()
            }
        }
    }
}

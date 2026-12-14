import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    required property var host
    property bool management: false
    property var normalRolePopupOwner: null
    readonly property string connectionId: management ? studio.managerConnectionId : studio.activeConnectionId
    readonly property var choices: management ? studio.managerModelChoices : studio.editorModelChoices
    readonly property var available: studio.connections.filter(c => c.kind !== "fish" && c.kind !== "azure")
    readonly property var selected: available.find(c => c.id === connectionId) || ({})
    readonly property bool singleVision: selected.singleVisionModel === true
    readonly property string selectedModel: singleVision ? (selected.model || "") : (choices[selected.id] ?? selected.model ?? "")
    readonly property bool local: selected.kind === "local"
    readonly property bool loading: studio.loadingModelConnections.includes(selected.id)
    readonly property var models: {
        const items = []
        if (singleVision)
            return selectedModel ? [{label: selectedModel + " · 已指定", value: selectedModel}] : []
        if (!local && selected.kind !== "api") items.push({label: "官方默认", value: ""})
        const saved = selected.savedModels || []
        const known = [selectedModel, selected.model].concat(saved, selected.visionModels || [],
            saved.length ? [] : (selected.recentModels || []).concat(selected.models || []))
        const seen = new Set()
        for (const id of known) {
            if (id && !seen.has(id)) {
                const visual = (selected.visionModels || []).includes(id) || selected.visionModel === id
                items.push({label: visual ? id + " · 视觉" : id, value: id})
                seen.add(id)
            }
        }
        if (local && !items.length) items.push({label: "本机模型", value: ""})
        if (!local) {
            items.push({label: "管理模型…", action: "manage"})
        }
        return items
    }
    readonly property int modelIndex: Math.max(0, models.findIndex(m => !m.action && m.value === selectedModel))
    spacing: 5
    AntComboBox {
        id: connections
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "chatConnectionChoice"
        Layout.fillWidth: true
        Layout.preferredWidth: 84
        Layout.minimumWidth: 40
        implicitHeight: Theme.controlSm
        Accessible.name: "选择 AI 连接"
        textRole: "name"
        model: root.available.concat([{name:"管理连接…", id:""}])
        currentIndex: Math.max(0, root.available.findIndex(c => c.id === root.connectionId))
        onActivated: i => {
            const id = model[i].id
            if (id) studio.selectChatConnection(id, root.management)
            else root.host.showManager("模型连接")
            currentIndex = Qt.binding(() => Math.max(0, root.available.findIndex(c => c.id === root.connectionId)))
        }
    }
    AntComboBox {
        id: modelPicker
        normalRolePopupOwner: root.normalRolePopupOwner
        objectName: "chatModelChoice"
        Layout.fillWidth: true
        Layout.preferredWidth: 116
        Layout.minimumWidth: 48
        implicitHeight: Theme.controlSm
        Accessible.name: "选择 AI 模型"
        textRole: "label"
        model: root.models
        enabled: !root.local && !root.singleVision
        currentIndex: root.modelIndex
        displayText: root.local ? "本机模型" : root.selectedModel || (root.selected.kind === "api" ? "选择模型" : "官方默认")
        onActivated: i => {
            const item = root.models[i]
            if (item.action === "manage") root.host.showModels(root.selected.id)
            else studio.selectChatModel(root.selected.id, item.value, root.management)
            currentIndex = Qt.binding(() => root.modelIndex)
        }
    }
}

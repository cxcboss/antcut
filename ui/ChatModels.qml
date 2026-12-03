import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    required property var host
    readonly property var available: studio.connections.filter(c => c.kind !== "fish" && c.kind !== "azure")
    readonly property var selected: available.find(c => c.id === studio.activeConnectionId) || ({})
    readonly property bool local: selected.kind === "local"
    readonly property bool loading: studio.loadingModelConnections.includes(selected.id)
    readonly property var models: {
        const items = []
        if (!local && selected.kind !== "api") items.push({label: "官方默认", value: ""})
        const saved = selected.savedModels || []
        const known = [selected.model].concat(saved, saved.length ? [] : (selected.recentModels || []).concat(selected.models || []))
        const seen = new Set()
        for (const id of known) {
            if (id && !seen.has(id)) {
                items.push({label: id, value: id})
                seen.add(id)
            }
        }
        if (local && !items.length) items.push({label: "本机模型", value: ""})
        if (!local) {
            items.push({label: "管理模型…", action: "manage"})
        }
        return items
    }
    readonly property int modelIndex: Math.max(0, models.findIndex(m => !m.action && m.value === (selected.model || "")))
    spacing: 5
    AntComboBox {
        id: connections
        objectName: "chatConnectionChoice"
        Layout.fillWidth: true
        Layout.preferredWidth: 84
        Layout.minimumWidth: 40
        implicitHeight: 26
        Accessible.name: "选择 AI 连接"
        textRole: "name"
        model: root.available.concat([{name:"管理连接…", id:""}])
        currentIndex: Math.max(0, root.available.findIndex(c => c.id === studio.activeConnectionId))
        onActivated: i => {
            const id = model[i].id
            if (id) studio.activeConnectionId = id
            else root.host.showManager("模型连接")
            currentIndex = Qt.binding(() => Math.max(0, root.available.findIndex(c => c.id === studio.activeConnectionId)))
        }
    }
    AntComboBox {
        id: modelPicker
        objectName: "chatModelChoice"
        Layout.fillWidth: true
        Layout.preferredWidth: 116
        Layout.minimumWidth: 48
        implicitHeight: 26
        Accessible.name: "选择 AI 模型"
        textRole: "label"
        model: root.models
        enabled: !root.local
        currentIndex: root.modelIndex
        displayText: root.local ? "本机模型" : root.selected.model || (root.selected.kind === "api" ? "选择模型" : "官方默认")
        onActivated: i => {
            const item = root.models[i]
            if (item.action === "manage") root.host.showModels(root.selected.id)
            else studio.chooseChatModel(root.selected.id, item.value)
            currentIndex = Qt.binding(() => root.modelIndex)
        }
    }
}

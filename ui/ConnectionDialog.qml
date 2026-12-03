import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

AntDialog {
    id: sheet
    objectName: "connectionEditor"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: Math.min(500, parent ? parent.width - 36 : 500)
    title: record.id ? "编辑模型连接" : "添加模型连接"
    property var record: ({})
    signal modelsRequested(string id)
    property bool chooseAfterSave: false
    property string savedId: ""
    readonly property var providers: [
        {id:"generic", kind:"api", name:"通用 API · Chat Completions"},
        {id:"mimo", kind:"api", name:"小米 MiMo · 按量 API", endpoint:"https://api.xiaomimimo.com/v1", model:"mimo-v2.6-pro"},
        {id:"mimo-token", kind:"api", name:"小米 MiMo · Token 套餐", endpoint:"https://token-plan-cn.xiaomimimo.com/v1", model:"mimo-v2.6-flash"},
        {id:"opencode", kind:"api", name:"OpenCode Console / Zen", endpoint:"https://opencode.ai/inference/openai/v1", model:""},
        {id:"opencode-go", kind:"api", name:"OpenCode Go", endpoint:"https://opencode.ai/inference/go/openai/v1", model:""},
        {id:"deepseek", kind:"api", name:"DeepSeek", endpoint:"https://api.deepseek.com", model:"deepseek-flash"},
        {id:"codex", kind:"codex", name:"Codex · 官方登录"},
        {id:"gemini", kind:"gemini", name:"Google Antigravity · 官方登录"},
        {id:"fish", kind:"fish", name:"Fish Audio · 配音"},
        {id:"azure", kind:"azure", name:"Azure Speech · 配音"}
    ]
    readonly property var provider: providers[type.currentIndex] || providers[0]
    readonly property string kind: provider.kind
    readonly property bool voiceService: kind === "fish" || kind === "azure"
    readonly property bool usesAddress: kind === "api" || voiceService
    property string saveError: ""
    readonly property string addressError: usesAddress && endpoint.text.trim().length
                                           ? studio.connectionEndpointError(endpoint.text) : ""
    readonly property bool complete: nameInput.text.trim().length > 0 && !addressError
                                     && (kind !== "api" || endpoint.text.trim().length > 0)
                                     && (kind !== "azure" || (endpoint.text.trim().length > 0 && (secret.text.length > 0 || record.hasKey)))

    function edit(row) {
        record = row || {}
        const tokenHost = /^https:\/\/token-plan-(cn|sgp|ams)\.xiaomimimo\.com(?:[:/]|$)/i
        const preset = record.kind === "api" && tokenHost.test(record.endpoint || "") ? "mimo-token" : record.provider
        const known = providers.findIndex(p => p.id === preset && p.kind === record.kind)
        type.currentIndex = known < 0 ? Math.max(0, providers.findIndex(p => p.kind === (record.kind || "api"))) : known
        nameInput.text = record.name || ""
        endpoint.text = record.endpoint || ""
        modelInput.text = record.model || ""
        secret.clear()
        cli.text = record.cliPath || ""
        sendImages.checked = !!(record.vision || record.visionModel)
        visionAutomatic.checked = record.visionAuto !== false
        visionModel.text = record.visionModel || ""
        advanced.checked = !!(sendImages.checked || record.cliPath)
        saveError = ""
        scroll.contentY = 0
        open()
    }
    function commit() {
        if (!complete) return
        chooseAfterSave = kind === "api" && (!record.id || !modelInput.text.trim())
        savedId = ""
        const value = {kind: kind, provider: provider.id, name: nameInput.text.trim(), model: modelInput.text.trim(),
                       visionAuto: kind === "api" && visionAutomatic.checked,
                       vision: !voiceService && sendImages.checked,
                       visionModel: !voiceService && sendImages.checked ? visionModel.text.trim() : "",
                       cliPath: usesAddress ? "" : cli.text.trim(), endpoint: usesAddress ? endpoint.text.trim() : ""}
        if (record.id) value.id = record.id
        if (usesAddress && secret.text.length) value.apiKey = secret.text
        if (studio.saveConnection(value)) {
            const id = savedId
            const showModels = chooseAfterSave
            accept()
            if (showModels && id) Qt.callLater(() => sheet.modelsRequested(id))
        } else saveError = studio.error
    }
    Connections {
        target: studio
        function onConnectionSaved(id) {
            if (sheet.visible) sheet.savedId = id
        }
    }
    onClosed: secret.clear()
    onOpened: if (!record.id) nameInput.forceActiveFocus()

    component Caption: LabelText {
        color: Theme.secondary
        font.pixelSize: 12
        Layout.preferredWidth: 78
        Layout.alignment: Qt.AlignVCenter
    }
    contentItem: Flickable {
        id: scroll
        clip: true
        implicitHeight: Math.min(form.implicitHeight, (sheet.parent ? sheet.parent.height : 640) - 158)
        contentWidth: width
        contentHeight: form.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { policy: scroll.contentHeight > scroll.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        ColumnLayout {
            id: form
            width: scroll.width - (scroll.contentHeight > scroll.height ? 14 : 0)
            spacing: 12
            GridLayout {
                columns: 2
                columnSpacing: 12
                rowSpacing: 11
                Layout.fillWidth: true
                Caption { text: "连接方式" }
                AntComboBox {
                    id: type
                    objectName: "connectionKind"
                    Layout.fillWidth: true
                    enabled: sheet.record.id !== "codex-official" && sheet.record.id !== "azure-speech"
                    Accessible.name: "连接方式"
                    model: sheet.providers.map(p => p.name)
                    onActivated: index => {
                        const provider = sheet.providers[index]
                        nameInput.text = provider.id === "generic" ? "" : provider.name
                        endpoint.text = provider.endpoint || ""
                        modelInput.text = provider.model || ""
                        secret.clear()
                        sendImages.checked = false
                        visionAutomatic.checked = true
                        visionModel.clear()
                        saveError = ""
                        if (provider.endpoint) secret.forceActiveFocus()
                    }
                }
                Caption { text: "连接名称" }
                AntField {
                    id: nameInput
                    objectName: "managerName"
                    Layout.fillWidth: true
                    Accessible.name: "连接名称"
                    readOnly: sheet.record.id === "codex-official"
                    placeholderText: "在模型列表中显示的名称"
                }
                Caption { visible: sheet.usesAddress; text: "服务地址" }
                AntField {
                    id: endpoint
                    objectName: "connectionEndpoint"
                    Layout.fillWidth: true
                    visible: sheet.usesAddress
                    Accessible.name: "服务地址"
                    placeholderText: sheet.kind === "fish" ? "https://api.fish.audio" : sheet.kind === "azure" ? "https://eastasia.tts.speech.microsoft.com" : "基础地址或完整的 /chat/completions 地址"
                }
                Item { visible: !!sheet.addressError; implicitHeight: 1 }
                LabelText {
                    visible: !!sheet.addressError
                    Layout.fillWidth: true
                    text: sheet.addressError
                    wrapMode: Text.Wrap
                    color: Theme.danger
                    font.pixelSize: 12
                }
                Caption { text: "模型 ID"; visible: !sheet.voiceService }
                AntField {
                    id: modelInput
                    objectName: "connectionModel"
                    Layout.fillWidth: true
                    visible: !sheet.voiceService
                    Accessible.name: "模型 ID"
                    placeholderText: sheet.kind === "api" ? "可手填，或保存后获取并选择" : "默认使用官方工具的模型"
                }
                Caption { text: "API Key"; visible: sheet.usesAddress }
                AntField {
                    id: secret
                    objectName: "connectionKey"
                    Layout.fillWidth: true
                    visible: sheet.usesAddress
                    Accessible.name: "API Key"
                    echoMode: TextInput.Password
                    placeholderText: sheet.record.hasKey ? "已存入钥匙串，留空沿用"
                        : sheet.provider.id === "mimo-token" ? "套餐密钥（tp- 或 ttp-）" : "服务需要鉴权时填写"
                }
            }
            Rectangle { visible: !sheet.voiceService; Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            RowLayout {
                visible: !sheet.voiceService
                Layout.fillWidth: true
                AntCheckBox {
                    id: advanced
                    text: "高级设置"
                }
            }
            GridLayout {
                visible: advanced.checked && !sheet.voiceService
                columns: 2
                rowSpacing: 9
                columnSpacing: 12
                Layout.fillWidth: true
                Caption { visible: !sheet.usesAddress; text: "CLI 路径" }
                AntField { id: cli; visible: !sheet.usesAddress; Layout.fillWidth: true; Accessible.name: "CLI 路径"; placeholderText: "自动查找官方工具" }
                Caption { visible: sheet.kind === "api"; text: "视觉检测" }
                AntCheckBox { id: visionAutomatic; visible: sheet.kind === "api"; text: "自动检测并选用"; checked: true }
                Caption { text: "画面分析" }
                AntCheckBox {
                    id: sendImages
                    objectName: "connectionVision"
                    text: "发送抽样画面给模型"
                    onToggled: if (!checked && sheet.record.vision) visionAutomatic.checked = false
                }
                Caption { visible: sendImages.checked || sheet.kind === "api"; text: "视觉模型" }
                AntField {
                    id: visionModel
                    visible: sendImages.checked || sheet.kind === "api"
                    Layout.fillWidth: true
                    Accessible.name: "视觉模型"
                    placeholderText: visionAutomatic.checked ? "自动选择，也可填写模型 ID" : "可选"
                    onTextEdited: if (text.trim()) sendImages.checked = true
                }
            }
            LabelText { visible: !!sheet.saveError; text: sheet.saveError; color: Theme.danger; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    footer: RowLayout {
        spacing: 8
        Item { Layout.fillWidth: true }
        ActionButton { text: "取消"; Layout.bottomMargin: 16; onClicked: sheet.reject() }
        ActionButton {
            objectName: "saveConnection"
            text: sheet.kind === "api" && (!sheet.record.id || !modelInput.text.trim()) ? "保存并选模型" : "保存连接"
            primary: true
            enabled: sheet.complete
            Layout.rightMargin: 20
            Layout.bottomMargin: 16
            onClicked: sheet.commit()
        }
    }
}

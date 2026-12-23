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
    signal deleteRequested(var record)
    property string savedId: ""
    readonly property var savedRecord: studio.connections.find(c => c.id === record.id) || ({})
    readonly property bool testing: studio.testingConnections.includes(record.id)
    readonly property var providers: [
        {id:"generic", kind:"api", name:"通用 API · Chat Completions"},
        {id:"openai", kind:"api", name:"OpenAI", endpoint:"https://api.openai.com/v1"},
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
    readonly property bool storedSingleVision: record.singleVisionModel === true
    readonly property bool canChooseSingleVision: Qt.platform.os === "osx" && !record.id && provider.id === "generic"
    readonly property bool useSingleVision: storedSingleVision || (canChooseSingleVision && singleVision.checked)
    property string saveError: ""
    readonly property string addressError: usesAddress && endpoint.text.trim().length
                                           ? studio.connectionEndpointError(endpoint.text) : ""
    readonly property bool complete: nameInput.text.trim().length > 0 && !addressError
                                     && (kind !== "api" || endpoint.text.trim().length > 0)
                                     && (!useSingleVision || (modelInput.text.trim().length > 0 && modelInput.text.trim().length <= 256
                                                              && (storedSingleVision ? record.hasKey : secret.text.trim().length > 0)))
                                     && (kind !== "azure" || (endpoint.text.trim().length > 0 && (secret.text.length > 0 || record.hasKey)))

    property int catalogToken: 0
    property var options: []
    property bool fetching: false
    property bool catalogFailed: false
    property bool automaticModel: false
    function defaultName(p) {
        const base = p.id === "generic" ? "通用 API" : p.name
        const rows = studio.connections.filter(c => c.id !== record.id)
        const used = new Set(rows.map(c => c.name))
        let index = 1 + rows.filter(c => c.provider === p.id).length
        let text = index === 1 ? base : base + " " + index
        while (used.has(text)) text = base + " " + (++index)
        return text
    }
    function invalidateCatalog() {
        debounce.stop()
        if (automaticModel) modelInput.clear()
        automaticModel = false
        ++catalogToken
        fetching = false
        catalogFailed = false
        options = []
    }
    function refresh() {
        debounce.stop()
        if (!visible || useSingleVision || kind !== "api" || addressError || !endpoint.text.trim()) return
        fetching = true
        catalogFailed = false
        studio.previewModels(++catalogToken, record.id || "", endpoint.text.trim(), secret.text.trim())
    }
    Timer { id: debounce; interval: 850; onTriggered: sheet.refresh() }
    onUseSingleVisionChanged: invalidateCatalog()
    function edit(row) {
        invalidateCatalog()
        record = row || {}
        singleVision.checked = false
        const tokenHost = /^https:\/\/token-plan-(cn|sgp|ams)\.xiaomimimo\.com(?:[:/]|$)/i
        const preset = record.kind === "api" && tokenHost.test(record.endpoint || "") ? "mimo-token" : record.provider
        const known = providers.findIndex(p => p.id === preset && p.kind === record.kind)
        type.currentIndex = known < 0 ? Math.max(0, providers.findIndex(p => p.kind === (record.kind || "api"))) : known
        nameInput.text = record.name || defaultName(provider)
        endpoint.text = provider.id === "openai" ? provider.endpoint : (record.endpoint || "")
        modelInput.text = record.model || ""
        secret.clear()
        options = record.models || []
        cli.text = record.cliPath || ""
        saveError = ""
        scroll.contentY = 0
        open()
    }
    function commit(closeSheet = true) {
        if (!complete) return false
        savedId = ""
        const value = {kind: kind, provider: provider.id, name: nameInput.text.trim(), model: modelInput.text.trim(),
                       visionAuto: kind === "api" && !useSingleVision,
                       cliPath: usesAddress ? "" : cli.text.trim(), endpoint: usesAddress ? endpoint.text.trim() : ""}
        if (useSingleVision) {
            value.singleVisionModel = true
            value.vision = true
            value.visionModel = value.model
        }
        if (record.id) value.id = record.id
        if (usesAddress && secret.text.length) value.apiKey = secret.text
        if (studio.saveConnection(value)) {
            record = studio.connections.find(c => c.id === savedId) || record
            automaticModel = false
            invalidateCatalog()
            secret.clear()
            saveError = ""
            if (closeSheet) accept()
            return true
        }
        saveError = studio.error
        return false
    }
    Connections {
        target: studio
        function onModelsPreviewed(token, models) {
            if (sheet.catalogToken !== token || !sheet.visible) return
            sheet.fetching = false
            sheet.catalogFailed = !models.length
            if (!models.length) return
            sheet.options = models
            if (!modelInput.text.trim()) {
                sheet.automaticModel = true
                modelInput.text = models.find(m => /^gpt-.*luna$/i.test(m)) ||
                                  models.find(m => /^gpt-[0-9.]+$/i.test(m)) || models[0]
            }
        }
        function onConnectionSaved(id) {
            if (sheet.visible) sheet.savedId = id
        }
    }
    onClosed: { invalidateCatalog(); secret.clear() }
    onOpened: if (!record.id) type.forceActiveFocus()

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
                Caption { text: "服务厂商" }
                AntComboBox {
                    id: type
                    objectName: "connectionKind"
                    Layout.fillWidth: true
                    enabled: !sheet.storedSingleVision && sheet.record.id !== "codex-official" && sheet.record.id !== "azure-speech"
                    Accessible.name: "服务厂商"
                    model: sheet.providers.map(p => p.name)
                    onActivated: index => {
                        singleVision.checked = false
                        const provider = sheet.providers[index]
                        sheet.invalidateCatalog()
                        nameInput.text = sheet.defaultName(provider)
                        endpoint.text = provider.endpoint || ""
                        modelInput.text = provider.model || ""
                        secret.clear()
                        saveError = ""
                        if (provider.endpoint) secret.forceActiveFocus()
                    }
                }
                Caption { visible: endpoint.visible; text: "服务地址" }
                AntField {
                    id: endpoint
                    objectName: "connectionEndpoint"
                    Layout.fillWidth: true
                    visible: sheet.usesAddress && sheet.provider.id !== "openai"
                    Accessible.name: "服务地址"
                    readOnly: sheet.storedSingleVision || sheet.provider.id === "openai"
                    onTextEdited: {
                        sheet.invalidateCatalog()
                        if (secret.text.length) secret.clear()
                    }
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
                Caption { text: "API Key"; visible: sheet.usesAddress }
                AntField {
                    id: secret
                    objectName: "connectionKey"
                    Layout.fillWidth: true
                    visible: sheet.usesAddress
                    Accessible.name: "API Key"
                    readOnly: sheet.storedSingleVision
                    echoMode: TextInput.Password
                    onTextEdited: {
                        sheet.invalidateCatalog()
                        if (text.trim() && sheet.kind === "api" && !sheet.useSingleVision) debounce.restart()
                    }
                    onAccepted: if (!sheet.fetching) sheet.refresh()
                    placeholderText: sheet.record.hasKey ? "已保存，留空沿用"
                        : sheet.provider.id === "mimo-token" ? "套餐密钥（tp- 或 ttp-）" : "服务需要鉴权时填写"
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
                Caption { text: "默认模型"; visible: !sheet.voiceService }
                RowLayout {
                    visible: !sheet.voiceService
                    Layout.fillWidth: true
                    spacing: 6
                    AntField {
                        id: modelInput
                        objectName: "connectionModel"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 80
                        Accessible.name: "模型 ID"
                        onTextEdited: sheet.automaticModel = false
                        readOnly: sheet.storedSingleVision
                        placeholderText: sheet.kind === "api" ? "自动获取或手动填写模型 ID" : "使用官方工具的默认模型"
                    }
                    ActionButton {
                        objectName: "refreshConnectionModels"
                        visible: sheet.kind === "api" && !sheet.useSingleVision
                        enabled: !sheet.fetching && !sheet.addressError && !!endpoint.text.trim()
                        text: sheet.fetching ? "获取中…" : "刷新"
                        Accessible.name: "刷新模型列表"
                        onClicked: sheet.refresh()
                    }
                }
                Caption { text: "可用模型"; visible: choices.visible }
                AntComboBox {
                    id: choices
                    objectName: "apiModelChoices"
                    visible: sheet.kind === "api" && !sheet.useSingleVision && sheet.options.length > 0
                    Layout.fillWidth: true
                    Accessible.name: "可用模型"
                    model: sheet.options
                    currentIndex: sheet.options.indexOf(modelInput.text)
                    displayText: currentIndex < 0 ? "选择模型" : currentText
                    onActivated: index => {
                        sheet.automaticModel = false
                        modelInput.text = sheet.options[index]
                    }
                }
                Item { visible: sheet.catalogFailed; implicitHeight: 1 }
                LabelText {
                    visible: sheet.catalogFailed
                    Layout.fillWidth: true
                    color: Theme.secondary
                    text: "未获取到模型，请检查密钥和地址，或手动填写模型 ID。"
                    wrapMode: Text.Wrap
                }
                Caption { visible: !sheet.usesAddress; text: "CLI 路径" }
                AntField {
                    id: cli
                    visible: !sheet.usesAddress
                    Layout.fillWidth: true
                    Accessible.name: "CLI 路径"
                    placeholderText: "自动查找官方工具"
                }
            }
            LabelText {
                readonly property string route: studio.videoRoute(sheet.kind, endpoint.text.trim(), modelInput.text.trim())
                visible: !!route
                objectName: "videoConnectionHint"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                text: route === "openai_video" ? "剪辑时自动将所选时段上传至 OpenAI，分析后请求删除。"
                    : "GPT-6.3 Astra 可通过 Codex 视频工具查看剪辑片段。工具不可用时自动改用抽帧。"
            }
            AntCheckBox {
                id: singleVision
                objectName: "singleVisionModelOnly"
                visible: sheet.canChooseSingleVision
                text: "整片剪辑只用此模型，不自动探测"
            }
            LabelText {
                visible: sheet.useSingleVision
                Layout.fillWidth: true
                text: sheet.storedSingleVision ? "已锁定。更换地址、型号或密钥需新建连接。" : "需填写 API Key 和视觉模型。保存不测试，首次发送才请求。"
                wrapMode: Text.Wrap
                color: Theme.secondary
            }
            RowLayout {
                visible: !!sheet.record.id
                Layout.fillWidth: true
                ActionButton {
                    objectName: "test_" + sheet.record.id
                    visible: !sheet.storedSingleVision
                    text: sheet.testing ? "测试中…" : "测试连接"
                    enabled: sheet.complete && !sheet.testing
                    onClicked: if (sheet.commit(false)) studio.testConnection(sheet.record.id)
                }
                ActionButton {
                    visible: !sheet.usesAddress
                    text: "登录"
                    enabled: sheet.complete
                    onClicked: if (sheet.commit(false)) studio.authorizeConnection(sheet.record.id)
                }
                ActionButton {
                    visible: !sheet.voiceService && !sheet.storedSingleVision
                    text: "管理模型"
                    onClicked: if (sheet.commit(false)) sheet.modelsRequested(sheet.record.id)
                }
                Item { Layout.fillWidth: true }
                ActionButton {
                    visible: !sheet.record.builtIn
                    text: "删除连接"
                    onClicked: sheet.deleteRequested(sheet.record)
                }
            }
            LabelText { visible: !!sheet.saveError; text: sheet.saveError; color: Theme.danger; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    footer: ColumnLayout {
        LabelText {
            objectName: "connectionTestResult"
            visible: !sheet.testing && !!sheet.savedRecord.lastTest
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            text: sheet.savedRecord.lastError || "连接测试通过"
            color: sheet.savedRecord.lastError ? Theme.danger : Theme.secondary
            wrapMode: Text.Wrap
            font.pixelSize: 12
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; Layout.bottomMargin: 16; onClicked: sheet.reject() }
            ActionButton {
                objectName: "saveConnection"
                text: "保存连接"
                primary: true
                enabled: sheet.complete
                Layout.rightMargin: 20
                Layout.bottomMargin: 16
                onClicked: sheet.commit()
            }
        }
    }
}

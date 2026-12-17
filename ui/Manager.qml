import QtQuick
import "ConnectionGroups.js" as Groups
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native

Item {
    id: root
    required property var host
    required property string section
    property var current: ({})
    property var styleMix: ({})
    property string draftCaptionColor: "#ffffff"
    property string draftOutlineColor: "#000000"
    readonly property var captionPositions: [
        {id: "top", name: "上方"}, {id: "center", name: "居中"}, {id: "bottom", name: "下方"}
    ]
    property string draftPreset: ""
    property string draftTtsConnection: ""
    property string previewSlot: ""
    readonly property var styleRecords: section === "剪辑风格" ? root.host.styleSnapshot : []
    property string selectedStyleId: ""
    property real savedStyleOffset: 0
    function rememberPosition() {
        savedStyleOffset = list.contentY - list.originY
    }
    function restorePosition() {
        if (section !== "剪辑风格") return
        list.forceLayout()
        list.contentY = list.originY + Math.max(0,Math.min(savedStyleOffset,list.contentHeight-list.height))
    }
    readonly property var styleChoices: styleRecords.map(s => ({id:s.id,name:s.name}))
    readonly property var editingTask: editDialog.visible && section === "剪辑风格" && current.id ?
                                      studio.referenceTasks[current.id] || ({}) : ({})
    readonly property var connectionRows: section === "模型连接" ? Groups.ordered(studio.connections) : []
    property string memoryFilter: "全部"
    property string searchMemory: ""
    function referenceAudio(style) {
        return (style.features || {}).referenceAudio || style.referenceAudio || ""
    }
    function presetFor(style) {
        if (style.voicePreset)
            return style.voicePreset
        if (referenceAudio(style))
            return "reference"
        if (style.systemVoice)
            return "system"
        return (studio.voiceOptions[0] || {}).id || ""
    }
    function voiceOptionsFor(style) {
        return studio.voiceOptions.filter(v => v.id !== "reference" || !!referenceAudio(style))
    }
    function canPreview(presetId, style) {
        if (!presetId)
            return false
        return presetId === "system" || presetId.startsWith("fish:") || presetId.startsWith("azure:") ||
            !!studio.voiceModel.installed || (Qt.platform.os !== "windows" && !!style.cloneModel)
    }
    function auditionFor(style) {
        if (!style.ttsConnectionId)
            return presetFor(style)
        return studio.connections.some(c => c.id === style.ttsConnectionId && c.kind === "fish") ? "fish:" + style.ttsConnectionId : ""
    }
    function voiceSource(style) {
        return style.voiceStyleId ? styleRecords.find(s => s.id === style.voiceStyleId) || style : style
    }
    function alternateVoiceName(style) {
        const source = voiceSource(style)
        if (source !== style)
            return "随「" + source.name + "」"
        if (style.ttsConnectionId) {
            const service = studio.connections.find(c => c.id === style.ttsConnectionId)
            const learned = studio.voiceOptions.find(v => v.id === style.voicePreset && v.backend === "learned")
            return service ? (learned ? learned.name : service.name) : "配音服务已移除"
        }
        return ""
    }
    function stopPreview() {
        if (previewSlot && studio.previewVoiceId)
            studio.stopVoicePreview()
        previewSlot = ""
    }
    function togglePreview(slot, presetId, styleId, draftReferencePreset) {
        if (!presetId)
            return
        if (previewSlot === slot && studio.previewVoiceId === presetId) {
            studio.stopVoicePreview()
            return
        }
        previewSlot = slot
        studio.previewVoice(presetId, styleId, draftReferencePreset || "")
    }
    readonly property bool showingStyles: visible && section === "剪辑风格"
    onShowingStylesChanged: if (showingStyles && !studio.voiceModel.installed) studio.refreshVoiceModel()
    onVisibleChanged: {
        if (!visible && previewSlot)
            stopPreview()
    }
    onSectionChanged: {
        if (previewSlot)
            stopPreview()
    }
    function edit(record) {
        stopPreview()
        current = record || {}
        if (section === "模型连接") {
            connectionEditor.edit(current)
            return
        }
        fieldName.text = current.name || ""
        fieldText.text = current.text || current.writing || ""
        fieldPace.text = current.pace || ""
        writingExample.text = current.writingExample || ""
        learnedWriting.text = current.learnedWritingExample || ""
        learnedNotes.text = current.editNotes || ""
        const caption = current.captionStyle || {}
        draftCaptionColor = caption.color || "#ffffff"
        captionSize.value = caption.fontSize || 42
        draftOutlineColor = caption.outlineColor || "#000000"
        outlineToggle.checked = caption.outlineEnabled ?? true
        outlineShape.currentIndex = Math.max(0, outlineShape.model.findIndex(s => s.id === (caption.outlineJoin || "round")))
        captionPlate.checked = caption.backplate ?? false
        outlineSize.value = Math.round((caption.outlineWidth ?? 3) * outlineSize.precision)
        captionPosition.currentIndex = Math.max(0, captionPositions.findIndex(p => p.id === (caption.verticalAlign || "bottom")))
        exactPosition.checked = caption.captionX !== undefined || caption.captionY !== undefined
        positionX.value = Math.round((caption.captionX ?? .5) * 100 * positionX.precision)
        positionY.value = Math.round((caption.captionY ?? (caption.verticalAlign === "top" ? .12 :
                                                           caption.verticalAlign === "center" ? .5 : .88)) * 100 * positionY.precision)
        fieldVoice.text = current.voice || ""
        styleMix = {
            writingStyleId: current.writingStyleId || "",
            paceStyleId: current.paceStyleId || "",
            voiceStyleId: current.voiceStyleId || ""
        }
        draftPreset = current.voicePreset || (current.id ? "" : presetFor(current))
        draftTtsConnection = current.ttsConnectionId || ""
        cloneModel.text = current.cloneModel || ""
        voiceSettings.checked = !!current.ttsConnectionId
        mixOptions.checked = !!(styleMix.writingStyleId || styleMix.paceStyleId || styleMix.voiceStyleId)
        scope.currentIndex = Math.max(0, scope.model.findIndex(s => s.id === (current.scope || "global")))
        editDialog.page = 0
        editScroll.contentY = 0
        if (section === "剪辑风格") rememberPosition()
        editDialog.open()
        if (section === "剪辑风格" && !studio.voiceModel.installed) Qt.callLater(() => {
            if (editDialog.visible) studio.refreshVoiceModel()
        })
    }
    function save() {
        let record = Object.assign({}, current)
        if (section === "本地记忆") {
            record.text = fieldText.text.trim()
            record.scope = (scope.model[scope.currentIndex] || {}).id || "global"
            if (record.text)
                studio.saveMemory(record)
        }
        if (section === "剪辑风格") {
            const form = Object.assign({}, mixOptions.checked ? styleMix :
                {writingStyleId: "", paceStyleId: "", voiceStyleId: ""}, {
                name: fieldName.text.trim(), writing: fieldText.text, pace: fieldPace.text,
                writingExample: writingExample.text.trim(),
                learnedWritingExample: learnedWriting.text.trim(), editNotes: learnedNotes.text.trim(),
                voice: fieldVoice.text, voicePreset: draftPreset, cloneModel: cloneModel.text.trim(),
                ttsConnectionId: draftTtsConnection
            })
            if (!form.name)
                return
            let changes = {}
            for (const key of Object.keys(form)) {
                if (!current.id || (current[key] || "") !== form[key])
                    changes[key] = form[key]
            }
            const oldCaption = current.captionStyle || {}
            const position = captionPositions[captionPosition.currentIndex].id
            const oldExact = oldCaption.captionX !== undefined || oldCaption.captionY !== undefined
            const sizeChanged = captionSize.value !== (oldCaption.fontSize || 42)
            const outlineChanged = outlineSize.value !== Math.round((oldCaption.outlineWidth ?? 3) * outlineSize.precision)
            const outlineWidth = outlineChanged ? outlineSize.value / outlineSize.precision : oldCaption.outlineWidth ?? 3
            const outlineJoin = outlineShape.model[outlineShape.currentIndex].id
            const x = positionX.value / positionX.precision / 100
            const y = positionY.value / positionY.precision / 100
            const xChanged = positionX.value !== Math.round((oldCaption.captionX ?? .5) * 100 * positionX.precision)
            const yChanged = positionY.value !== Math.round((oldCaption.captionY ?? (oldCaption.verticalAlign === "top" ? .12 :
                                                                                  oldCaption.verticalAlign === "center" ? .5 : .88)) * 100 * positionY.precision)
            if (!current.id || sizeChanged ||
                draftCaptionColor !== (oldCaption.color || "#ffffff") || position !== (oldCaption.verticalAlign || "bottom") ||
                outlineToggle.checked !== (oldCaption.outlineEnabled ?? true) ||
                outlineJoin !== (oldCaption.outlineJoin || "round") || captionPlate.checked !== (oldCaption.backplate ?? false) ||
                outlineChanged || draftOutlineColor !== (oldCaption.outlineColor || "#000000") ||
                exactPosition.checked !== oldExact || (exactPosition.checked && (xChanged || yChanged))) {
                const look = Object.assign({}, oldCaption, {
                    fontSize: captionSize.value, color: draftCaptionColor, verticalAlign: position,
                    outlineEnabled: outlineToggle.checked, outlineWidth: outlineWidth, outlineColor: draftOutlineColor,
                    outlineJoin: outlineJoin, backplate: captionPlate.checked
                })
                if (sizeChanged && oldCaption.fontSizeRatio && oldCaption.fontSize)
                    look.fontSizeRatio = Math.min(1, oldCaption.fontSizeRatio * captionSize.value / oldCaption.fontSize)
                if (outlineChanged && oldCaption.outlineWidthRatio && oldCaption.outlineWidth)
                    look.outlineWidthRatio = Math.min(1, oldCaption.outlineWidthRatio * outlineWidth / oldCaption.outlineWidth)
                if (exactPosition.checked) {
                    if (!oldExact || xChanged) look.captionX = x
                    if (!oldExact || yChanged) look.captionY = y
                } else {
                    delete look.captionX
                    delete look.captionY
                }
                changes.captionStyle = look
            }
            if (Object.keys(changes).length)
                studio.saveStyle(current.id ? Object.assign({id: current.id}, changes) : changes)
        }

    }
    function revealStyle(id) {
        const index = styleRecords.findIndex(style => style.id === id)
        if (index >= 0) {
            selectedStyleId = id
            list.forceLayout()
            list.positionViewAtIndex(index, ListView.Contain)
        }
    }
    function openLearning(id) {
        learn.styleId = id
        sampleName.clear()
        learn.open()
    }
    function erase(record) {
        current = record
        confirmDelete.open()
    }
    component ModelInstall: RowLayout {
        spacing: 8
        LabelText {
            Layout.fillWidth: true
            font.pixelSize: 12
            color: Theme.secondary
            wrapMode: Text.Wrap
            text: {
                const model = studio.voiceModel
                if (!model.busy)
                    return Qt.platform.os === "windows" ? "本地千问声音克隆需下载约 920 MB" : "自然音色和声音克隆需要本机模型（约 1.7 GB）"
                const bytes = Number(model.downloadedBytes) || 0
                const total = Number(model.totalBytes) || 0
                const amount = bytes && total ? " · " + Math.min(100, Math.floor(bytes * 100 / total)) + "%" : ""
                return (model.phase || "正在安装配音模型") + amount
            }
        }
        ActionButton {
            objectName: parent.objectName + "Action"
            enabled: !studio.voiceModel.busy
            text: studio.voiceModel.busy ? "安装中" : "安装配音模型"
            onClicked: studio.installVoiceModel("")
        }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 9
        RowLayout {
            Layout.fillWidth: true
            LabelText {
                Layout.fillWidth: true
                font.pixelSize: 12
                color: Theme.secondary
                text: root.section === "素材目录" ? studio.sources.length + " 个目录" : root.section === "本地记忆" ? studio.memories.length + " 条记忆" : root.section === "剪辑风格" ? root.styleRecords.length + " 个风格" : root.section === "模型连接" ? studio.connections.length + " 个连接" : studio.history.length + " 条记录"
            }
            AntField {
                visible: root.section === "本地记忆"
                Layout.preferredWidth: Math.min(140, root.width * .24)
                glyph: "homeSearch"
                placeholderText: "搜索记忆"
                onTextChanged: root.searchMemory = text
            }
            AntCheckBox {
                visible: root.section === "本地记忆"
                text: "自动记忆"
                checked: studio.autoMemory
                onToggled: studio.perform("setAutoMemory", {
                    enabled: checked
                })
            }
            AntComboBox {
                visible: root.section === "本地记忆"
                model: ["全部", "全局", "项目"]
                onActivated: root.memoryFilter = currentText
            }
            ActionButton {
                visible: root.section === "模型连接" && ["osx", "windows"].includes(Qt.platform.os)
                text: "本机画面模型"
                hint: "首次安装约 1.9 GB"
                onClicked: installVision.open()
            }
            ActionButton {
                visible: root.section === "素材目录"
                text: "＋ 添加目录"
                primary: true
                onClicked: root.host.pickFolder(true)
            }
            ActionButton {
                visible: root.section === "剪辑风格"
                objectName: "learnNewVideoStyle"
                text: "从视频学习…"
                onClicked: root.openLearning("")
            }
            ActionButton {
                visible: ["本地记忆", "模型连接", "剪辑风格"].includes(root.section)
                primary: true
                objectName: root.section === "模型连接" ? "addConnection" : ""
                glyph: "editPlus"
                text: root.section === "剪辑风格" ? "新增风格" : root.section === "模型连接" ? "添加连接" : "新增"
                onClicked: root.edit({})
            }
            ActionButton {
                visible: root.section === "编辑历史" && root.host.editing
                text: "撤销一轮 AI 编辑"
                enabled: !studio.busy && studio.history.length > 0
                onClicked: studio.undoRound()
            }
        }
        ListView {
            id: list
            displayMarginEnd: root.section === "剪辑风格" ? 220 : 0
            objectName: "managerList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 7
            model: root.section === "素材目录" ? studio.sources : root.section === "本地记忆" ? studio.memories.filter(m => (m.text || "").includes(root.searchMemory) && (root.memoryFilter === "全部" || (root.memoryFilter === "项目") === (m.scope !== "global"))) : root.section === "剪辑风格" ? root.styleRecords.length : root.section === "模型连接" ? root.connectionRows : studio.history
            LabelText {
                anchors.centerIn: parent
                visible: list.count === 0
                text: root.section === "本地记忆" ? "暂无记忆" : "暂无记录"
                color: Theme.muted
            }
            ScrollBar.vertical: ScrollBar {}
            delegate: root.section === "剪辑风格" ? styleDelegate : root.section === "模型连接" ? connectionsDelegate : recordsDelegate
            Component {
                id: styleDelegate
                Rectangle {
                    id: summary
                    required property int index
                    readonly property var record: root.styleRecords[index] || ({})
                    readonly property var task: record.id ? studio.referenceTasks[record.id] || ({}) : ({})
                    readonly property bool learning: task.status === "running"
                    readonly property var study: record.referenceStudy || ({})
                    readonly property var traits: study.narrative || ({})
                    readonly property string example: String(record.writingExample ||
                        (study.examples || []).find(e => e.line)?.line || record.learnedWritingExample ||
                        study.writingExample || "").split(/\r?\n/).find(line => line.trim()) || ""
                    readonly property var voice: root.voiceSource(record)
                    readonly property string preset: root.auditionFor(voice)
                    readonly property string slot: "card_" + record.id
                    readonly property bool listening: root.previewSlot === slot && !!preset && studio.previewVoiceId === preset
                    readonly property bool cloud: /^(fish|azure):/.test(preset)
                    width: list.width - 12
                    height: Math.max(Theme.controlSm * 2, description.implicitHeight + 24, cover.visible ? 94 : 0)
                    // A finished card grows in place. Keep its last line in view only
                    // when the user is still looking at the selected learning task.
                    onHeightChanged: {
                        if (!record.id || learning || root.selectedStyleId !== record.id || height <= Theme.controlSm * 2) return
                        fitCard.restart()
                    }
                    Timer {
                        id: fitCard
                        interval: 0
                        onTriggered: {
                            if (root.selectedStyleId === summary.record.id && summary.y >= list.contentY &&
                                    summary.y < list.contentY + list.height && summary.y + summary.height > list.contentY + list.height &&
                                    !list.moving) root.revealStyle(summary.record.id)
                        }
                    }
                    radius: Theme.controlRadius
                    color: Theme.inset
                    border.color: summary.learning && root.selectedStyleId === record.id ? Theme.focus : Theme.line
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12
                        Image {
                            id: cover
                            objectName: "styleCover_" + summary.record.id
                            visible: !!summary.record.coverUrl && status !== Image.Error && summary.width > 460
                            Layout.preferredWidth: 102
                            Layout.preferredHeight: 70
                            source: summary.record.coverUrl || ""
                            asynchronous: true
                            sourceSize: Qt.size(306, 210)
                            fillMode: Image.PreserveAspectFit
                            clip: true
                            Accessible.name: "参考样片封面"
                        }
                        ColumnLayout {
                            id: description
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 4
                            LabelText {
                                Layout.fillWidth: true
                                objectName: "styleName_" + summary.record.id
                                font.weight: Font.DemiBold
                                text: summary.record.name || ""
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                visible: !!(summary.traits.perspective || summary.traits.humor || summary.traits.naming)
                                Repeater {
                                    model: [
                                        ["视角", summary.traits.perspective],
                                        ["幽默", summary.traits.humor],
                                        ["称呼", summary.traits.naming]
                                    ].filter(pair => !!pair[1])
                                    LabelText {
                                        required property var modelData
                                        objectName: "styleTrait_" + summary.record.id + "_" + modelData[0]
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: modelData[0] + " · " + modelData[1]
                                        font.pixelSize: 12
                                        color: Theme.focus
                                        HoverHandler { id: traitHover }
                                        ToolTip.visible: truncated && traitHover.hovered
                                        ToolTip.delay: 350
                                        ToolTip.text: text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                                    }
                                }
                            }
                            LabelText {
                                objectName: "styleExample_" + summary.record.id
                                Layout.fillWidth: true
                                visible: !!summary.example
                                text: "“" + summary.example + "”"
                                font.pixelSize: 13
                            }
                            LabelText {
                                Layout.fillWidth: true
                                objectName: "styleDescription_" + summary.record.id
                                color: summary.task.status === "failed" ? Theme.danger : Theme.secondary
                                font.pixelSize: 12
                                text: summary.learning || summary.task.status === "failed" ? summary.task.phase :
                                    root.previewSlot === summary.slot && studio.previewVoiceStatus ? studio.previewVoiceStatus :
                                    [summary.record.pace,summary.record.writing].filter(Boolean)
                                    .map(t => String(t).slice(0,100).replace(/\s+/g," ")).join(" · ") ||
                                    summary.record.voice || "自定义风格"
                            }
                        }
                        RowLayout {
                            visible: summary.learning
                            spacing: 8
                            AntSpinner { objectName: "learningSpinner_" + summary.record.id }
                            LabelText {
                                objectName: "learningLabel_" + summary.record.id
                                text: "正在学习中 " + Math.round(summary.task.progress || 0) + "%"
                                color: Theme.secondary
                                font.pixelSize: 12
                                Accessible.role: Accessible.StaticText
                                Accessible.name: text
                            }
                        }
                        ActionButton {
                            objectName: "styleListen_" + summary.record.id
                            visible: !summary.learning && !!summary.preset
                            enabled: !summary.learning && (summary.listening || root.canPreview(summary.preset, summary.voice))
                            text: summary.listening ? "停止" : summary.cloud ? "云试听" : "试听"
                            hint: summary.cloud ? "通过所选配音服务生成试听" : "试听这个风格的配音"
                            HoverHandler { id: unavailable; enabled: !parent.enabled }
                            ToolTip.visible: unavailable.hovered || (enabled && hovered)
                            ToolTip.text: enabled ? hint : "请先安装配音模型或在编辑中选择可用音色"
                            Accessible.name: text + " " + (summary.record.name || "")
                            onClicked: root.togglePreview(summary.slot, summary.preset, summary.voice.id, summary.voice.voicePreset)
                        }
                        ActionButton {
                            visible: !summary.learning
                            enabled: !summary.learning
                            objectName: "edit_" + summary.record.id
                            text: "编辑"
                            onClicked: root.edit(summary.record)
                        }
                    }
                }
            }
            Component {
                id: connectionsDelegate
                Column {
                    required property int index
                    required property var modelData
                    width: list.width - 12
                    spacing: 8
                    LabelText {
                        visible: index === 0 || Groups.section(root.connectionRows[index - 1] || {}) !== text
                        text: Groups.section(modelData)
                        font.weight: Font.DemiBold
                        color: Theme.secondary
                        topPadding: index === 0 ? 0 : 8
                    }
                    ConnectionRow {
                        width: parent.width
                        modelData: parent.modelData
                        onEditRequested: record => root.edit(record)
                    }
                }
            }
            Component {
                id: recordsDelegate
                Rectangle {
                    id: card
                    required property var modelData
                    readonly property var record: modelData || ({})
                    width: ListView.view.width - 4
                    height: content.implicitHeight + 20
                    radius: 7
                    color: cardTap.pressed ? Theme.pressed : cardHover.hovered ? Theme.hover : Theme.inset
                    border.color: root.current.id === record.id ? Theme.focus : Theme.line
                    HoverHandler { id: cardHover }
                    TapHandler { id: cardTap; onTapped: root.current = card.record }
                    ColumnLayout {
                        id: content
                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 6
                        LabelText {
                            Layout.fillWidth: true
                            Layout.maximumWidth: content.width
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            text: card.record.name || card.record.text || card.record.label || card.record.path || ""
                        }
                        LabelText {
                            Layout.fillWidth: true
                            visible: !!text
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                            color: Theme.secondary
                            text: root.section === "本地记忆" ? (card.record.scope === "global" ? "全局" : (studio.projects.find(p => p.id === card.record.scope) || {}).name || "项目") : root.section === "编辑历史" ? [card.record.actor, card.record.createdAt].filter(Boolean).join(" · ") : ""
                        }
                        RowLayout {
                            visible: root.section === "素材目录"
                            Layout.fillWidth: true
                            ActionButton {
                                text: "添加到对话"
                                onClicked: {
                                    studio.attachUrls([card.record.path])
                                    root.host.closeManager()
                                }
                            }
                            ActionButton {
                                text: "在 Finder 显示"
                                onClicked: studio.showFile(card.record.path)
                            }
                            ActionButton {
                                text: "移除"
                                onClicked: studio.perform("removeSource", {
                                    path: card.record.path
                                })
                            }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            visible: root.section === "本地记忆"
                            ActionButton {
                                objectName: "edit_" + (card.record.id || "")
                                text: "编辑"
                                onClicked: root.edit(card.record)
                            }
                            ActionButton {
                                text: "删除"
                                onClicked: root.erase(card.record)
                            }
                        }
                    }
                }
            }
        }
    }
    AntDialog {
        id: installVision
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "安装本机画面模型"
        standardButtons: Dialog.Ok | Dialog.Cancel
        LabelText {
            text: Qt.platform.os === "windows"
                ? "剪辑时使用的基础画面识别已随软件安装。增强解说需要 Ollama 和约 1.9 GB 模型，首次安装 Ollama 还需额外磁盘空间。"
                : "首次下载约 1.9 GB，完成后可选用「本机画面解说」。"
            wrapMode: Text.Wrap
            width: 330
        }
        onAccepted: studio.installLocalVision()
    }
    ConnectionDialog {
        id: connectionEditor
        onModelsRequested: id => root.host.showModels(id)
        onDeleteRequested: record => {
            connectionEditor.close()
            root.erase(record)
        }
    }
    AntDialog {
        id: editDialog
        objectName: "managerEditor"
        anchors.centerIn: Overlay.overlay
        readonly property bool isStyle: root.section === "剪辑风格"
        property int page: 0
        onPageChanged: {
            if (root.previewSlot === "editor") root.stopPreview()
            editScroll.contentY = 0
        }
        width: Math.min(isStyle ? 660 : 470, (root.Window.window ? root.Window.window.width : 800) - 32)
        modal: true
        title: (root.current.id ? "编辑" : "新增") + root.section
        standardButtons: Dialog.Save | Dialog.Cancel
        acceptEnabled: root.section === "本地记忆" ? !!fieldText.text.trim() : !!fieldName.text.trim()
        onClosed: if (root.previewSlot === "editor") root.stopPreview()
        onAccepted: {
            root.save()
            root.restorePosition()
        }
        contentItem: ColumnLayout {
            spacing: 12
            RowLayout {
                visible: root.section !== "本地记忆"
                Layout.fillWidth: true
                LabelText {
                    visible: fieldName.visible
                    text: "名称"
                }
                AntField {
                    id: fieldName
                    objectName: "managerName"
                    visible: root.section !== "本地记忆"
                    Layout.fillWidth: true
                    placeholderText: "输入风格名称"
                    Accessible.name: "风格名称"
                    readOnly: root.current.id === "codex-official"
                }
            }
            RowLayout {
                visible: root.section === "剪辑风格" && !!root.current.id
                Layout.fillWidth: true
                spacing: 8
                ActionButton {
                    objectName: "select_" + root.current.id
                    text: active ? "已选用" : "选用"
                    active: root.current.id === studio.activeStyleId
                    onClicked: studio.activeStyleId = root.current.id
                }
                ActionButton {
                    objectName: "learnStyle_" + root.current.id
                    text: "追加学习…"
                    enabled: root.editingTask.status !== "running"
                    onClicked: root.openLearning(root.current.id)
                }
                ActionButton {
                    objectName: "importVoice_" + root.current.id
                    enabled: root.editingTask.status !== "running"
                    text: "导入克隆音色…"
                    onClicked: {
                        root.stopPreview()
                        voiceFile.styleId = root.current.id
                        voiceFile.open()
                    }
                }
                Item { Layout.fillWidth: true }
                ActionButton {
                    objectName: "deleteStyle"
                    plain: true
                    visible: root.current.id !== "plain" && !root.current.builtIn
                    text: "删除"
                    onClicked: root.erase(root.current)
                }
            }
            LabelText {
                visible: !!text
                font.pixelSize: 12
                Layout.fillWidth: true
                text: root.editingTask.phase || ""
                color: root.editingTask.status === "failed" ? Theme.danger : Theme.secondary
            }
            RowLayout {
                visible: editDialog.isStyle
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: ["文案与节奏", "字幕", "配音", "风格组合", "学习分析"]
                    ActionButton {
                        required property int index
                        required property string modelData
                        objectName: "stylePage_" + index
                        visible: index !== 4 || !!studyNotes.study.summary
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: modelData
                        active: editDialog.page === index
                        plain: true
                        onClicked: editDialog.page = index
                    }
                }
            }
            Rectangle { visible: editDialog.isStyle; Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                id: editScroll
                clip: true
                implicitHeight: editDialog.isStyle ? Math.min(410, (root.Window.window?.height ?? 640) - 336)
                                                   : fields.implicitHeight
                contentHeight: fields.implicitHeight
                contentWidth: width
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {
                    policy: editScroll.contentHeight > editScroll.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }
                ColumnLayout {
                    id: fields
                    width: editScroll.width - (editScroll.contentHeight > editScroll.height ? 12 : 0)
                    spacing: 8
                    GridLayout {
                        visible: editDialog.isStyle && editDialog.page === 0
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8
                        LabelText { text: "剪辑节奏" }
                        AntField {
                            id: fieldPace
                            placeholderText: "例如，开场快切，关键动作后留白"
                            Layout.fillWidth: true
                            Accessible.name: "剪辑节奏"
                        }
                    }
                    LabelText {
                        visible: fieldText.visible
                        text: root.section === "本地记忆" ? "记忆内容" : "文案风格"
                    }
                    AntTextScroll {
                        visible: root.section === "本地记忆" || (editDialog.isStyle && editDialog.page === 0)
                        Layout.fillWidth: true
                        editor: fieldText
                        minimumEditorHeight: 74
                        maximumEditorHeight: 144
                        AntTextArea {
                            id: fieldText
                            Accessible.name: root.section === "本地记忆" ? "记忆内容" : "文案风格"
                            placeholderText: editDialog.isStyle ? "描述叙述视角、语气和用词习惯" : ""
                            objectName: "managerText"
                        }
                    }
                    LabelText {
                        visible: writingExample.visible
                        text: "示例文案"
                    }
                    AntTextScroll {
                        visible: editDialog.isStyle && editDialog.page === 0
                        Layout.fillWidth: true
                        editor: writingExample
                        minimumEditorHeight: 80
                        maximumEditorHeight: 144
                        AntTextArea {
                            id: writingExample
                            objectName: "styleWritingExample"
                            placeholderText: "粘贴一段希望模仿的文案"
                            Accessible.name: "示例文案"
                        }
                    }
                    LabelText { visible: learnedWriting.visible; text: "已学习的文案" }
                    AntTextScroll {
                        visible: editDialog.isStyle && editDialog.page === 0 && (!!root.current.learnedWritingExample ||
                                 (!root.current.builtIn && !!root.current.editNotes))
                        Layout.fillWidth: true
                        editor: learnedWriting
                        minimumEditorHeight: 94
                        maximumEditorHeight: 144
                        AntTextArea {
                            id: learnedWriting
                            objectName: "styleLearnedWriting"
                            Accessible.name: "已学习的文案"
                        }
                    }
                    LabelText { visible: learnedNotes.visible; text: learnedNotes.title }
                    AntTextScroll {
                        visible: editDialog.isStyle && editDialog.page === 0 && !!root.current.editNotes
                        Layout.fillWidth: true
                        editor: learnedNotes
                        minimumEditorHeight: 96
                        maximumEditorHeight: 144
                        AntTextArea {
                            id: learnedNotes
                            readonly property string title: root.current.builtIn ? "剪辑规则" : "已学习的剪辑特点"
                            objectName: "styleLearnedNotes"
                            Accessible.name: title
                        }
                    }
                    LabelText { visible: studyNotes.visible; text: "画面与台词分析" }
                    AntTextScroll {
                        visible: editDialog.isStyle && editDialog.page === 4 && !!studyNotes.study.summary
                        Layout.fillWidth: true
                        editor: studyNotes
                        minimumEditorHeight: 180
                        maximumEditorHeight: Math.max(180, editScroll.height - 36)
                        AntTextArea {
                            id: studyNotes
                            objectName: "styleSceneStudy"
                            readonly property var study: root.current.referenceStudy || ({})
                            readOnly: true
                            textFormat: TextEdit.PlainText
                            Accessible.name: "画面与台词分析"
                            text: {
                                if (!study.summary) return ""
                                const lines = [study.summary]
                                if (study.sampledFrames > 0 && study.matchedFrames !== undefined) {
                                    const source = {timedSubtitle: "样片字幕", localAsr: "本地语音转写"}[study.speechSource]
                                    lines.push("画面附近有时间码的台词 " + study.matchedFrames + "/" + study.sampledFrames + " 帧" +
                                               (source ? " · " + source : ""))
                                }
                                const rhythm = study.rhythm || ({})
                                if (study.speechWindowsPlanned > 0 && study.speechScannedMs !== undefined)
                                    lines.push("音轨已读取 " + study.speechWindowsRead + "/" + study.speechWindowsPlanned + " 段，共 " +
                                        Math.round(study.speechScannedMs / 1000) + " 秒")
                                if (rhythm.visualScanMs > 0)
                                    lines.push("扫描画面 " + Math.round(rhythm.visualScanMs / 1000) + " 秒，明显变化 " + rhythm.strongChanges + " 处（含运动与闪光）")
                                if (study.captionLines !== undefined)
                                    lines.push(study.captionLines ? "核对字幕 " + study.captionLines + " 句，典型行长 " + study.medianCaptionChars + " 字" : "未找到稳定字幕，沿用原设置")
                                const traits = study.narrative || ({})
                                for (const [key, label] of [
                                    ["perspective", "叙述人称与视角"], ["naming", "角色取名与称呼"],
                                    ["persona", "讲述者性格"], ["roles", "角色关系与对白"],
                                    ["audience", "观众互动"], ["diction", "用词与口头禅"],
                                    ["flow", "连读与停顿"], ["humor", "幽默与回扣"],
                                    ["arc", "开场、转折与收尾"], ["emotion", "情绪与语气"],
                                    ["reaction", "动作与反应镜头"], ["sound", "原声与留白"]
                                ]) {
                                    if (traits[key]) lines.push(label + "\n" + traits[key])
                                }
                                if (study.packagingRules?.length) lines.push("画面包装\n" + study.packagingRules.join("\n"))
                                if (study.writingRules?.length) lines.push("文案规则\n" + study.writingRules.join("\n"))
                                if (study.editingRules?.length) lines.push("剪辑规则\n" + study.editingRules.join("\n"))
                                for (const example of study.examples || []) {
                                    const title = (Number(example.atMs) / 1000).toFixed(1) + " 秒 · " + example.scene
                                    lines.push([title, example.line, example.reason, example.edit].filter(Boolean).join("\n"))
                                }
                                return lines.join("\n\n")
                            }
                        }
                    }
                    AntComboBox {
                        id: scope
                        visible: root.section === "本地记忆"
                        textRole: "name"
                        model: [
                            {
                                id: "global",
                                name: "所有项目"
                            }
                        ].concat(root.section === "本地记忆" && root.visible ? studio.projects.filter(p => !p.trashedAt) : [])
                        Layout.fillWidth: true
                    }
                    GridLayout {
                        visible: editDialog.isStyle && editDialog.page === 1
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 14
                        LabelText { text: "字幕样式" }
                        RowLayout {
                            Layout.fillWidth: true
                            AntComboBox {
                                id: captionPosition
                                objectName: "styleCaptionPosition"
                                Accessible.name: "字幕位置"
                                enabled: !exactPosition.checked
                                Layout.fillWidth: true
                                model: root.captionPositions
                                textRole: "name"
                                currentIndex: 2
                            }
                            InspectorNumber {
                                id: captionSize
                                objectName: "styleCaptionSize"
                                label: "字幕字号"
                                amount: 42
                                minimum: 8
                                maximum: 512
                            }
                            ActionButton {
                                objectName: "styleCaptionColor"
                                text: "字色"
                                hint: "字幕颜色 " + root.draftCaptionColor
                                onClicked: {
                                    styleColor.selectedColor = root.draftCaptionColor
                                    styleColor.open()
                                }
                            }
                            Rectangle {
                                implicitWidth: 15
                                implicitHeight: 15
                                radius: 4
                                color: root.draftCaptionColor
                                border.color: Theme.strongLine
                            }
                        }
                        LabelText { text: "字幕位置" }
                        RowLayout {
                            Layout.fillWidth: true
                            AntCheckBox {
                                id: exactPosition
                                text: "精确位置"
                            }
                            LabelText { visible: exactPosition.checked; text: "横" }
                            InspectorNumber {
                                id: positionX
                                objectName: "styleCaptionX"
                                visible: exactPosition.checked
                                amount: 50
                                label: "字幕横向位置"
                                minimum: 0; maximum: 100; decimals: 1; increment: 1; suffix: "%"
                            }
                            LabelText { visible: exactPosition.checked; text: "纵" }
                            InspectorNumber {
                                id: positionY
                                objectName: "styleCaptionY"
                                visible: exactPosition.checked
                                amount: 88
                                label: "字幕纵向位置"
                                minimum: 0; maximum: 100; decimals: 1; increment: 1; suffix: "%"
                            }
                        }
                        LabelText { text: "字幕描边" }
                        RowLayout {
                            Layout.fillWidth: true
                            AntCheckBox {
                                id: outlineToggle
                                text: "开启"
                                Accessible.name: "风格字幕描边"
                            }
                            InspectorNumber {
                                id: outlineSize
                                visible: outlineToggle.checked
                                label: "描边粗细"
                                minimum: .5; maximum: 24; decimals: 1; increment: .5; suffix: "px"
                                amount: 3
                            }
                            ActionButton {
                                visible: outlineToggle.checked
                                text: "颜色"
                                hint: "描边颜色 " + root.draftOutlineColor
                                onClicked: {
                                    styleOutlineColor.selectedColor = root.draftOutlineColor
                                    styleOutlineColor.open()
                                }
                            }
                            Rectangle {
                                visible: outlineToggle.checked
                                implicitWidth: 15; implicitHeight: 15; radius: 4
                                color: root.draftOutlineColor
                                border.color: Theme.strongLine
                            }
                        }
                        LabelText { text: "描边样式"; visible: outlineToggle.checked }
                        AntComboBox {
                            id: outlineShape
                            Layout.fillWidth: true
                            visible: outlineToggle.checked
                            Accessible.name: "风格字幕描边样式"
                            textRole: "label"
                            model: [{id: "round", label: "圆角"}, {id: "miter", label: "尖角"}, {id: "bevel", label: "斜角"}]
                        }
                        LabelText { text: "字幕底板" }
                        AntCheckBox { id: captionPlate; text: "显示底板" }
                    }
                    GridLayout {
                        visible: editDialog.isStyle && editDialog.page === 2
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 14
                        LabelText { text: "配音描述" }
                        AntField {
                            id: fieldVoice
                            placeholderText: "描述音色、语速和情绪"
                            Layout.fillWidth: true
                            Accessible.name: "配音描述"
                        }
                        LabelText { text: "配音音色" }
                        VoicePicker {
                            id: editVoice
                            objectName: "editVoice"
                            visible: fieldVoice.visible
                            Layout.fillWidth: true
                            readonly property var draftStyle: Object.assign({}, root.current, {
                                voiceStyleId: mixOptions.checked ? root.styleMix.voiceStyleId || "" : "",
                                ttsConnectionId: root.draftTtsConnection,
                                voicePreset: root.draftPreset,
                                cloneModel: cloneModel.text.trim()
                            })
                            readonly property var source: root.voiceSource(draftStyle)
                            readonly property string auditionPreset: root.auditionFor(source)
                            alternateName: root.alternateVoiceName(draftStyle)
                            options: visible ? root.voiceOptionsFor(root.current) : []
                            presetId: alternateName ? "" : auditionPreset
                            cloudPreview: /^(fish|azure):/.test(auditionPreset)
                            canPreview: root.canPreview(auditionPreset, source)
                            previewing: root.previewSlot === "editor" && !!auditionPreset && studio.previewVoiceId === auditionPreset
                            onPreviewRequested: root.togglePreview("editor", auditionPreset, source.id || "", source.voicePreset)
                            onChosen: id => {
                                root.stopPreview()
                                root.draftPreset = id
                                root.styleMix = Object.assign({}, root.styleMix, {voiceStyleId: ""})
                                root.draftTtsConnection = ""
                            }
                        }
                    }
                    LabelText {
                        visible: fieldVoice.visible && root.previewSlot === "editor" && !!text
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        color: Theme.secondary
                        wrapMode: Text.Wrap
                        text: root.previewSlot === "editor" ? studio.previewVoiceStatus : ""
                    }
                    ModelInstall {
                        objectName: "editModelInstall"
                        visible: fieldVoice.visible && (!studio.voiceModel.installed || !!studio.voiceModel.busy)
                        Layout.fillWidth: true
                    }
                    AntCheckBox {
                        id: voiceSettings
                        visible: fieldVoice.visible
                        text: "高级配音设置"
                    }
                    LabelText {
                        visible: ttsConnection.visible
                        text: "配音服务"
                    }
                    AntComboBox {
                        id: ttsConnection
                        visible: fieldVoice.visible && voiceSettings.checked
                        Layout.fillWidth: true
                        textRole: "name"
                        currentIndex: model.findIndex(c => c.id === root.draftTtsConnection)
                        displayText: currentIndex < 0 ? "配音服务已移除" : currentText
                        model: [
                            {
                                id: "",
                                name: "本机配音"
                            }
                        ].concat(studio.connections.filter(c => c.kind === "fish"))
                        onActivated: index => {
                            root.stopPreview()
                            root.draftTtsConnection = model[index].id
                            root.styleMix = Object.assign({}, root.styleMix, {voiceStyleId: ""})
                            if (root.draftTtsConnection && !root.draftPreset.startsWith("learned:"))
                                root.draftPreset = "reference"
                            else if (root.draftPreset === "reference" && !root.referenceAudio(root.current))
                                root.draftPreset = (studio.voiceOptions[0] || {}).id || ""
                        }
                    }
                    RowLayout {
                        visible: Qt.platform.os !== "windows" && ttsConnection.visible && ttsConnection.currentIndex === 0
                        Layout.fillWidth: true
                        AntField {
                            id: cloneModel
                            Layout.fillWidth: true
                            placeholderText: "本地 Qwen3-TTS 模型目录（可选）"
                        }
                        ActionButton {
                            text: "选择"
                            onClicked: modelFolder.open()
                        }
                    }
                    LabelText {
                        visible: editDialog.isStyle && editDialog.page === 3 && root.host.editing
                        text: "当前项目 · 选择后立即生效"
                        font.weight: Font.DemiBold
                    }
                    RowLayout {
                        visible: editDialog.isStyle && editDialog.page === 3 && root.host.editing
                        Layout.fillWidth: true
                        Repeater {
                            model: [["文案", "writingStyleId"], ["节奏", "paceStyleId"], ["配音", "voiceStyleId"]]
                            ColumnLayout {
                                id: dim
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 3
                                LabelText {
                                    text: dim.modelData[0]
                                    font.pixelSize: 11
                                }
                                AntComboBox {
                                    Layout.fillWidth: true
                                    objectName: "project_" + dim.modelData[1]
                                    textRole: "name"
                                    model: [
                                        {
                                            id: "",
                                            name: "随当前风格"
                                        }
                                    ].concat(root.host.editing && editDialog.visible ? root.styleChoices : [])
                                    currentIndex: Math.max(0, model.findIndex(s => s.id === (studio.project[dim.modelData[1]] || "")))
                                    onActivated: i => {
                                        let ids = {
                                            writingStyleId: studio.project.writingStyleId || "",
                                            paceStyleId: studio.project.paceStyleId || "",
                                            voiceStyleId: studio.project.voiceStyleId || ""
                                        }
                                        ids[dim.modelData[1]] = model[i].id
                                        studio.perform("setStyleDimensions", ids)
                                    }
                                }
                            }
                        }
                    }
                    AntCheckBox {
                        id: mixOptions
                        objectName: "styleMixOptions"
                        visible: editDialog.isStyle && editDialog.page === 3
                        text: "为此风格组合文案、节奏与配音"
                    }
                    LabelText {
                        visible: editDialog.isStyle && editDialog.page === 3 && !mixOptions.checked
                        text: "默认使用本风格的设置。勾选后，可分别选用其他风格的文案、节奏或配音。"
                        color: Theme.secondary
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        visible: editDialog.isStyle && editDialog.page === 3 && mixOptions.checked
                        Layout.fillWidth: true
                        Repeater {
                            model: [["文案", "writingStyleId"], ["节奏", "paceStyleId"], ["配音", "voiceStyleId"]]
                            ColumnLayout {
                                id: styleSlot
                                required property var modelData
                                Layout.fillWidth: true
                                LabelText {
                                    text: styleSlot.modelData[0]
                                    font.pixelSize: 11
                                }
                                AntComboBox {
                                    objectName: "edit_" + styleSlot.modelData[1]
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 90
                                    textRole: "name"
                                    model: [
                                        {
                                            id: "",
                                            name: "本风格"
                                        }
                                    ].concat(mixOptions.checked ? root.styleChoices.filter(s => s.id !== root.current.id) : [])
                                    currentIndex: Math.max(0, model.findIndex(s => s.id === (root.styleMix[styleSlot.modelData[1]] || "")))
                                    onActivated: i => {
                                        if (styleSlot.modelData[1] === "voiceStyleId")
                                            root.stopPreview()
                                        let mix = Object.assign({}, root.styleMix)
                                        mix[styleSlot.modelData[1]] = model[i].id
                                        root.styleMix = mix
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Native.FileDialog {
        id: voiceFile
        objectName: "voiceReferenceFile"
        property string styleId: ""
        title: "导入克隆音色"
        nameFilters: ["人声录音或视频 (*.wav *.m4a *.mp3 *.aac *.aiff *.aif *.flac *.ogg *.mp4 *.mov *.m4v *.mkv *.webm)", "所有文件 (*)"]
        onAccepted: studio.importVoiceReference(styleId, selectedFile)
    }
    Native.ColorDialog {
        id: styleOutlineColor
        title: "描边颜色"
        onAccepted: root.draftOutlineColor = selectedColor.toString()
    }
    Native.ColorDialog {
        id: styleColor
        title: "字幕颜色"
        onAccepted: root.draftCaptionColor = selectedColor.toString()
    }
    Native.FolderDialog {
        id: modelFolder
        title: "选择本地 Qwen3-TTS 模型目录"
        onAccepted: cloneModel.text = decodeURIComponent(selectedFolder.toString().replace(/^file:\/\//, ""))
    }
    AntDialog {
        id: learn
        property string styleId: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        readonly property bool needsCloud: sceneStudy.checked || writing.checked || pace.checked || captionLook.checked
        acceptEnabled: (sceneStudy.checked || writing.checked || pace.checked || voice.checked || captionLook.checked)
            && (!needsCloud || learningModel.currentValue?.connectionId !== "custom" || !!learningConnection.currentValue && !!learningModelId.text.trim())
        width: Math.min(Theme.consentDialogMaximumWidth, (root.Window.window?.width ?? 800) - 32)
        objectName: "learnVideoStyleDialog"
        title: styleId ? "追加学习" : "从视频学习风格"
        standardButtons: Dialog.Ok | Dialog.Cancel
        readonly property var providers: studio.connections.filter(row => ["api", "gemini", "codex"].includes(row.kind))
        readonly property var models: {
            const rows = [{title: "使用已配置的云端模型", route: {connectionId:"", model:""}}]
            for (const connection of providers) {
                const names = new Set([...(connection.visionModels || []), connection.visionModel])
                names.add(connection.model)
                if (!connection.model && (connection.kind === "codex" || (connection.kind === "gemini" && (!connection.hasKey || connection.authMode === "official"))))
                    rows.push({title: connection.name + " · 官方默认", route: {connectionId:connection.id, model:""}})
                for (const model of names)
                    if (model) rows.push({title: connection.name + " · " + model, route: {connectionId:connection.id, model:model}})
            }
            if (providers.length) rows.push({title:"自定义模型", route:{connectionId:"custom", model:""}})
            return rows
        }
        onOpened: {
            standardButton(Dialog.Ok).text = "选择样片…"
            learningModel.currentIndex = 0
            voice.checked = false
            sceneStudy.checked = writing.checked = pace.checked = captionLook.checked = true
            learningScroll.contentY = 0
        }
        contentItem: Flickable {
            id: learningScroll
            implicitHeight: Math.min(learningFields.implicitHeight, Math.max(0, (root.Window.window?.height ?? 640) - 160))
            contentWidth: width
            contentHeight: learningFields.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: learningScroll.contentHeight > learningScroll.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
            ColumnLayout {
                id: learningFields
                width: learningScroll.width - (learningScroll.contentHeight > learningScroll.height ? 12 : 0)
                spacing: 8
                LabelText { visible: sampleName.visible; text: "风格名称（选填）" }
                AntField {
                    id: sampleName
                    objectName: "newStyleSampleName"
                    visible: !learn.styleId
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 0
                    placeholderText: learn.needsCloud ? "留空由 AI 起名（2–8 个字）" : "风格名称（选填）"
                    Accessible.name: "新风格名称"
                }
                LabelText { visible: learn.needsCloud; text: "学习模型" }
                AntComboBox {
                    id: learningModel
                    visible: learn.needsCloud
                    objectName: "referenceLearningModel"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 0
                    model: learn.models
                    textRole: "title"
                    valueRole: "route"
                    Accessible.name: "学习模型"
                }
                AntComboBox {
                    id: learningConnection
                    objectName: "learningConnection"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 0
                    visible: learn.needsCloud && learningModel.currentValue?.connectionId === "custom"
                    model: learn.providers
                    textRole: "name"
                    valueRole: "id"
                    Accessible.name: "学习模型连接"
                }
                AntField {
                    id: learningModelId
                    objectName: "learningModelId"
                    visible: learningConnection.visible
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 0
                    maximumLength: 256
                    placeholderText: "云端模型 ID"
                    Accessible.name: "学习模型 ID"
                }
                LabelText {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 0
                    wrapMode: Text.Wrap
                    text: learn.needsCloud ? "将按勾选内容向所选云端模型发送样片抽帧、参考文稿或用于识别的音频片段。"
                                           : voice.checked ? "仅学习音色时，在本机处理参考录音。" : "请至少选择一项学习内容。"
                    color: Theme.secondary
                    font.pixelSize: 12
                }
                LabelText {
                    text: "学习内容"
                    font.weight: Font.DemiBold
                    Layout.topMargin: 6
                }
                GridLayout {
                    columns: 2
                    Layout.fillWidth: true
                    columnSpacing: 14
                    rowSpacing: 2
                    AntCheckBox { id: sceneStudy; text: "画面与台词"; checked: true; Layout.fillWidth: true }
                    AntCheckBox { id: writing; text: "文案与语气"; checked: true; Layout.fillWidth: true }
                    AntCheckBox { id: pace; text: "剪辑节奏"; checked: true; Layout.fillWidth: true }
                    AntCheckBox { id: captionLook; text: "字幕样式"; checked: true; Layout.fillWidth: true }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
                AntCheckBox {
                    id: voice
                    text: "提取已获授权的主要旁白音色"
                    checked: false
                }
                LabelText {
                    visible: voice.checked
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    text: "会在本机保留一小段参考人声，用于之后生成配音。无法确认主要旁白时跳过。"
                    wrapMode: Text.Wrap
                    color: Theme.secondary
                    font.pixelSize: 12
                }
            }
        }
        onAccepted: {
            let d = []
            if (sceneStudy.checked)
                d.push("scene")
            if (writing.checked)
                d.push("writing")
            if (pace.checked)
                d.push("pace")
            if (voice.checked)
                d.push("voice")
            if (captionLook.checked)
                d.push("caption")
            const route = learningModel.currentValue || {connectionId:"", model:""}
            if (d.length)
                root.host.learn(learn.styleId, d, sampleName.text,
                    route.connectionId === "custom" ? learningConnection.currentValue : route.connectionId,
                    route.connectionId === "custom" ? learningModelId.text.trim() : route.model)
        }
    }
    AntDialog {
        id: confirmDelete
        objectName: "confirmManagerDelete"
        anchors.centerIn: Overlay.overlay
        width: 320
        modal: true
        title: root.section === "模型连接" ? "删除这个连接？" : root.section === "剪辑风格" ? "删除这个风格？" : "删除这条记忆？"
        standardButtons: Dialog.Yes | Dialog.No
        LabelText {
            text: (root.current.name || root.current.text || "").slice(0, 64)
        }
        onAccepted: {
            if (root.section === "剪辑风格") {
                editDialog.close()
                studio.deleteStyle(root.current.id)
                root.restorePosition()
            } else if (root.section === "模型连接") studio.deleteConnection(root.current.id)
            else studio.deleteMemory(root.current.id)
        }
    }
}

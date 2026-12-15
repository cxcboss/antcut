import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import "JobState.js" as JobState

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
    readonly property var styleRecords: section === "剪辑风格" ? studio.styles : []
    property string selectedStyleId: ""
    property int viewRevision: 0

    function deliverReference(id, taskId, clonedVoice, revision) {
        if (!visible || section !== "剪辑风格" || viewRevision !== revision ||
                editDialog.visible || confirmDelete.visible || learn.visible || voiceFile.visible)
            return
        const index = styleRecords.findIndex(s => s.id === id)
        if (index < 0)
            return
        list.forceLayout()
        const card = list.itemAtIndex(index)
        if (card && card.record.id === id)
            card.receiveReference(taskId, clonedVoice)
    }
    Connections {
        target: studio
        function onReferenceSaved(id, taskId, clonedVoice) {
            if (root.visible && root.section === "剪辑风格") {
                const revision = root.viewRevision
                Qt.callLater(() => root.deliverReference(id, taskId, clonedVoice, revision))
            }
        }
    }
    readonly property var connectionRows: {
        const rows = studio.connections
        return rows.filter(c => c.id === "codex-official").concat(rows.filter(c => c.id !== "codex-official"))
    }
    property string jobFilter: "全部"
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
        return studio.styles.find(s => s.id === style.voiceStyleId) || style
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
    onVisibleChanged: {
        ++viewRevision
        if (!visible && previewSlot)
            stopPreview()
        if (visible && section === "剪辑风格")
            studio.refreshVoiceModel()
    }
    onSectionChanged: {
        ++viewRevision
        if (previewSlot)
            stopPreview()
        if (visible && section === "剪辑风格")
            studio.refreshVoiceModel()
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
        editScroll.contentY = 0
        editDialog.open()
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
            const form = Object.assign({}, styleMix, {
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
            list.positionViewAtIndex(index, ListView.Contain)
        }
    }
    function openLearning(id) {
        learn.styleId = id
        sampleName.clear()
        writing.checked = true
        captionLook.checked = !id
        pace.checked = !!id
        voice.checked = !!id
        learn.open()
    }
    function erase(record) {
        current = record
        confirmDelete.open()
    }
    function prog(j) {
        let p = Number(j.progress || 0)
        return Math.max(0, Math.min(1, p > 1 ? p / 100 : p))
    }
    readonly property var taskJobs: section === "批量任务"
        ? studio.jobs.filter(j => j.batchId || JobState.isProjectEdit(j)) : []
    readonly property var filteredJobs: taskJobs.filter(j => jobFilter === "全部" || JobState.label(j) === jobFilter)
    property var groups: {
        let byId = {}, out = []
        for (let j of filteredJobs) {
            let id = j.batchId || j.id
            if (!byId[id]) {
                byId[id] = {
                    id: id,
                    batchId: j.batchId || "",
                    items: []
                }
                out.push(byId[id])
            }
            byId[id].items.push(j)
        }
        return out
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
                text: root.section === "素材目录" ? studio.sources.length + " 个目录" : root.section === "批量任务" ? root.taskJobs.length + " 个任务" : root.section === "本地记忆" ? studio.memories.length + " 条记忆" : root.section === "剪辑风格" ? studio.styles.length + " 个风格" : root.section === "模型连接" ? studio.connections.length + " 个连接" : studio.history.length + " 条记录"
            }
            AntComboBox {
                visible: root.section === "批量任务"
                objectName: "managerJobFilter"
                model: ["全部", "排队中", "处理中", "待补充", "待确认", "已答复", "已完成", "部分已保存", "已暂停", "失败", "已取消"]
                onActivated: root.jobFilter = currentText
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
        ModelInstall {
            objectName: "voiceModelInstall"
            visible: root.section === "剪辑风格" && (!studio.voiceModel.installed || !!studio.voiceModel.busy)
            Layout.fillWidth: true
        }
        RowLayout {
            visible: root.section === "批量任务"
            Layout.fillWidth: true
            LabelText {
                text: "输出目录"
                font.pixelSize: 12
            }
            LabelText {
                text: studio.outputDirectory || "默认输出目录"
                Layout.fillWidth: true
                color: Theme.secondary
                font.pixelSize: 12
            }
            ActionButton {
                text: "更改"
                onClicked: root.host.selectOutputDirectory()
            }
        }
        RowLayout {
            visible: root.section === "剪辑风格" && root.host.editing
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
                        ].concat(studio.styles)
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
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 7
            model: root.section === "素材目录" ? studio.sources : root.section === "批量任务" ? root.groups : root.section === "本地记忆" ? studio.memories.filter(m => (m.text || "").includes(root.searchMemory) && (root.memoryFilter === "全部" || (root.memoryFilter === "项目") === (m.scope !== "global"))) : root.section === "剪辑风格" ? root.styleRecords.length : root.section === "模型连接" ? root.connectionRows : studio.history
            LabelText {
                anchors.centerIn: parent
                visible: list.count === 0
                text: root.section === "批量任务" ? "暂无任务" : root.section === "本地记忆" ? "暂无记忆" : "暂无记录"
                color: Theme.muted
            }
            ScrollBar.vertical: ScrollBar {}
            delegate: root.section === "模型连接" ? connectionsDelegate : recordsDelegate
            Component {
                id: connectionsDelegate
                ConnectionRow {
                    onEditRequested: record => root.edit(record)
                }
            }
            Component {
                id: recordsDelegate
                Rectangle {
                    id: card
                    required property var modelData
                    required property int index
                    readonly property bool isStyle: root.section === "剪辑风格"
                    readonly property var record: isStyle ? (root.styleRecords[index] || {}) : (modelData || {})
                    readonly property var referenceTask: isStyle && record.id ? (studio.referenceTasks[record.id] || {}) : ({})
                    readonly property bool learning: referenceTask.status === "running"
                    readonly property string styleId: isStyle ? (record.id || "") : ""
                    onStyleIdChanged: if (flightLayer.item) flightLayer.item.stop()
                    onLearningChanged: if (learning && flightLayer.item) flightLayer.item.stop()
                    readonly property var voiceSource: isStyle ? root.voiceSource(record) : ({})
                    readonly property string auditionPreset: isStyle ? root.auditionFor(voiceSource) : ""
                    readonly property string previewSlot: "card/" + (record.id || "")
                    width: ListView.view.width - 4
                    height: content.implicitHeight + 20
                    radius: 7
                    color: cardTap.pressed ? Theme.pressed : cardHover.hovered ? Theme.hover : Theme.inset
                    border.color: (isStyle ? root.selectedStyleId === record.id : root.current.id === record.id) ? Theme.focus : Theme.line
                    function receiveReference(taskId, clonedVoice) {
                        if (!flightLayer.item || referenceTask.taskId !== taskId || referenceTask.status !== "saved")
                            return
                        const from = clonedVoice ? cloneButton : learnButton
                        const to = clonedVoice ? voicePicker.choiceControl : styleName
                        const flight = flightLayer.item
                        if (!flight.bounds(from) || !flight.bounds(to))
                            return
                        const savedId = record.id
                        flight.startFrom(from, to, clonedVoice ? "参考音色" : "参考风格", clonedVoice ? "editWave" : "editTune", () => {
                            if (root.visible && isStyle && record.id === savedId && referenceTask.taskId === taskId)
                                root.selectedStyleId = savedId
                        })
                    }
                    Loader {
                        id: flightLayer
                        active: card.isStyle
                        anchors.fill: parent
                        z: 2
                        sourceComponent: ResultFlight { objectName: "referenceFlight_" + (card.record.id || "") }
                    }
                    HoverHandler { id: cardHover }
                    TapHandler {
                        id: cardTap
                        onTapped: {
                            root.current = card.record
                            if (card.isStyle)
                                root.selectedStyleId = card.record.id
                        }
                    }
                    ColumnLayout {
                        id: content
                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 6
                        LabelText {
                            id: styleName
                            visible: root.section !== "批量任务" || !!card.record.batchId
                            objectName: card.isStyle ? "styleName_" + card.record.id : ""
                            Layout.fillWidth: !card.isStyle
                            Layout.maximumWidth: content.width
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            text: root.section === "批量任务" ? "批次 · " + (card.record.items || []).length + " 个任务 · " + (card.record.items || []).filter(j => JobState.isEditComplete(j)).length + " 已完成" : card.record.name || card.record.text || card.record.label || card.record.path || ""
                        }
                        LabelText {
                            Layout.fillWidth: true
                            visible: !!text
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                            color: Theme.secondary
                            text: card.isStyle ? [card.record.writing, card.record.pace].filter(Boolean).join(" · ") : root.section === "本地记忆" ? (card.record.scope === "global" ? "全局" : (studio.projects.find(p => p.id === card.record.scope) || {}).name || "项目") : root.section === "编辑历史" ? [card.record.actor, card.record.createdAt].filter(Boolean).join(" · ") : ""
                        }
                        RowLayout {
                            visible: card.isStyle
                            Layout.fillWidth: true
                            Layout.topMargin: 3
                            spacing: 8
                            LabelText {
                                text: "配音音色"
                                font.pixelSize: 12
                            }
                            VoicePicker {
                                id: voicePicker
                                objectName: "styleVoice_" + (card.record.id || "")
                                Layout.fillWidth: true
                                options: card.isStyle ? root.voiceOptionsFor(card.record) : []
                                alternateName: card.isStyle ? root.alternateVoiceName(card.record) : ""
                                presetId: alternateName ? "" : card.auditionPreset
                                cloudPreview: /^(fish|azure):/.test(card.auditionPreset)
                                canPreview: root.canPreview(card.auditionPreset, card.voiceSource)
                                previewing: root.previewSlot === card.previewSlot && !!card.auditionPreset && studio.previewVoiceId === card.auditionPreset
                                onChosen: id => {
                                    root.stopPreview()
                                    studio.saveStyle({id: card.record.id, voicePreset: id, voiceStyleId: "", ttsConnectionId: ""})
                                }
                                onPreviewRequested: root.togglePreview(card.previewSlot, card.auditionPreset, card.voiceSource.id)
                            }
                            ActionButton {
                                id: cloneButton
                                enabled: !card.learning
                                objectName: "importVoice_" + (card.record.id || "")
                                text: "导入克隆音色…"
                                hint: "选择一段清晰的人声录音或视频"
                                onClicked: {
                                    root.stopPreview()
                                    voiceFile.styleId = card.record.id
                                    voiceFile.open()
                                }
                            }
                        }
                        LabelText {
                            objectName: card.isStyle ? "referenceStatus_" + card.record.id : ""
                            visible: card.isStyle && !!text
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            color: card.referenceTask.status === "failed" ? Theme.danger
                                   : card.referenceTask.status === "saved" ? Theme.success : Theme.secondary
                            text: card.referenceTask.phase || ""
                            wrapMode: Text.Wrap
                            Accessible.role: Accessible.StaticText
                        }
                        AntProgressBar {
                            objectName: card.isStyle ? "referenceProgress_" + card.record.id : ""
                            Layout.fillWidth: true
                            visible: card.learning
                            value: (card.referenceTask.progress || 0) / 100
                            Accessible.name: card.referenceTask.phase || ""
                        }
                        LabelText {
                            visible: card.isStyle && root.previewSlot === card.previewSlot && !!text
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            color: Theme.secondary
                            wrapMode: Text.Wrap
                            text: root.previewSlot === card.previewSlot ? studio.previewVoiceStatus : ""
                        }
                        Repeater {
                            model: root.section === "批量任务" ? (card.record.items || []) : []
                            ColumnLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    LabelText {
                                        text: modelData.name || "任务"
                                        Layout.fillWidth: true
                                    }
                                    JobStatusLabel {
                                        objectName: "libraryJobStatus-" + modelData.id
                                        job: modelData
                                    }
                                }
                                AntProgressBar {
                                    objectName: "managerJobProgress-" + modelData.id
                                    Layout.fillWidth: true
                                    visible: JobState.showEditProgress(modelData)
                                    value: root.prog(modelData)
                                    indeterminate: modelData.status === "running" && modelData.stage === "plan"
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    LabelText {
                                        text: JobState.detail(modelData)
                                        Layout.fillWidth: true
                                        font.pixelSize: 11
                                        wrapMode: Text.Wrap
                                    }
                                    ActionButton {
                                        objectName: "managerJobRetry-" + modelData.id
                                        visible: modelData.ordinarySelectedPlanVersion === undefined &&
                                            ["failed", "error", "cancelled", "stopped", "canceled", "paused"].includes(modelData.status)
                                        text: modelData.status === "paused" ? "恢复" : "重试"
                                        onClicked: studio.retryJob(modelData.id)
                                    }
                                    ActionButton {
                                        objectName: "managerJobCancel-" + modelData.id
                                        visible: ["pending", "queued", "running"].includes(modelData.status)
                                        text: "取消"
                                        onClicked: studio.cancelJob(modelData.id)
                                    }
                                    ActionButton {
                                        visible: !!modelData.outputPath
                                        text: "显示文件"
                                        onClicked: studio.showFile(modelData.outputPath)
                                    }
                                    ActionButton {
                                        visible: !!modelData.projectId
                                        text: "打开草稿"
                                        onClicked: studio.openProjectFromLibrary(modelData.projectId)
                                    }
                                }
                            }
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
                            visible: ["本地记忆", "剪辑风格"].includes(root.section)
                            ActionButton {
                                visible: card.isStyle

                                objectName: "select_" + (card.record.id || "")
                                text: active ? "已选用" : "选用"
                                active: card.record.id === studio.activeStyleId

                                onClicked: studio.activeStyleId = card.record.id
                            }
                            ActionButton {
                                objectName: "edit_" + (card.record.id || "")
                                text: "编辑"
                                onClicked: root.edit(card.record)
                            }
                            ActionButton {
                                visible: root.section === "剪辑风格"
                                id: learnButton
                                objectName: "learnStyle_" + (card.record.id || "")
                                enabled: !card.learning
                                text: "追加学习…"
                                onClicked: root.openLearning(card.record.id)
                            }
                            ActionButton {
                                visible: !(card.isStyle && (card.record.id === "plain" || card.record.builtIn))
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
        width: Math.min(470, (root.Window.window ? root.Window.window.width : 800) - 32)
        modal: true
        title: (root.current.id ? "编辑" : "新增") + root.section
        standardButtons: Dialog.Save | Dialog.Cancel
        acceptEnabled: root.section === "本地记忆" ? !!fieldText.text.trim() : !!fieldName.text.trim()
        onClosed: if (root.previewSlot === "editor") root.stopPreview()
        onAccepted: root.save()
        contentItem: Flickable {
            id: editScroll
            clip: true
            implicitHeight: Math.min(fields.implicitHeight, Math.max(200, (root.Window.window ? root.Window.window.height : 640) - 150))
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
                LabelText {
                    visible: fieldName.visible
                    text: "名称"
                }
                AntField {
                    id: fieldName
                    objectName: "managerName"
                    visible: root.section !== "本地记忆"
                    Layout.fillWidth: true
                    readOnly: root.current.id === "codex-official"
                }
                LabelText {
                    visible: fieldText.visible
                    text: root.section === "本地记忆" ? "记忆内容" : "文案风格"
                }
                AntTextArea {
                    id: fieldText
                    objectName: "managerText"
                    visible: root.section !== "模型连接"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 66
                    padding: 9
                    font.pixelSize: 13
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    background: Rectangle {
                        color: Theme.inset
                        radius: 6
                        border.color: fieldText.activeFocus ? Theme.focus : Theme.line
                    }
                }
                LabelText {
                    visible: writingExample.visible
                    text: "示例文案"
                }
                AntTextArea {
                    id: writingExample
                    objectName: "styleWritingExample"
                    visible: root.section === "剪辑风格"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    padding: 9
                    font.pixelSize: 13
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    placeholderText: "粘贴一段希望模仿的文案"
                    Accessible.name: "示例文案"
                    background: Rectangle {
                        color: Theme.inset
                        radius: 6
                        border.color: writingExample.activeFocus ? Theme.focus : Theme.line
                    }
                }
                LabelText { visible: learnedWriting.visible; text: "已学习的文案" }
                AntTextArea {
                    id: learnedWriting
                    objectName: "styleLearnedWriting"
                    visible: root.section === "剪辑风格" && (!!root.current.learnedWritingExample ||
                             (!root.current.builtIn && !!root.current.editNotes))
                    Layout.fillWidth: true
                    Layout.preferredHeight: 84
                    padding: 9
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    Accessible.name: "已学习的文案"
                }
                LabelText { visible: learnedNotes.visible; text: learnedNotes.title }
                AntTextArea {
                    id: learnedNotes
                    readonly property string title: root.current.builtIn ? "剪辑规则" : "已学习的剪辑特点"
                    objectName: "styleLearnedNotes"
                    visible: root.section === "剪辑风格" && !!root.current.editNotes
                    Layout.fillWidth: true
                    Layout.preferredHeight: 96
                    padding: 9
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    Accessible.name: title
                }
                LabelText { visible: studyNotes.visible; text: "画面与台词分析" }
                AntTextArea {
                    id: studyNotes
                    objectName: "styleSceneStudy"
                    readonly property var study: root.current.referenceStudy || ({})
                    visible: root.section === "剪辑风格" && !!study.summary
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(230, Math.max(92, implicitHeight))
                    Accessible.name: "画面与台词分析"
                    text: {
                        if (!study.summary) return ""
                        const lines = [study.summary]
                        if (study.sampledFrames > 0 && study.matchedFrames !== undefined) {
                            const source = {timedSubtitle: "样片字幕", localAsr: "本地语音转写"}[study.speechSource]
                            lines.push("画面附近有时间码的台词 " + study.matchedFrames + "/" + study.sampledFrames + " 帧" +
                                       (source ? " · " + source : ""))
                        }
                        if (study.writingRules?.length) lines.push("文案规则\n" + study.writingRules.join("\n"))
                        if (study.editingRules?.length) lines.push("剪辑规则\n" + study.editingRules.join("\n"))
                        for (const example of study.examples || []) {
                            const title = (Number(example.atMs) / 1000).toFixed(1) + " 秒 · " + example.scene
                            lines.push([title, example.line, example.reason, example.edit].filter(Boolean).join("\n"))
                        }
                        return lines.join("\n\n")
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
                    visible: root.section === "剪辑风格"
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 8
                    rowSpacing: 8
                    LabelText { text: "剪辑节奏" }
                    AntField {
                        id: fieldPace
                        Layout.fillWidth: true
                        Accessible.name: "剪辑节奏"
                    }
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
                    LabelText { text: "配音描述" }
                    AntField {
                        id: fieldVoice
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
                            voiceStyleId: root.styleMix.voiceStyleId || "",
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
                AntCheckBox {
                    id: mixOptions
                    visible: fieldVoice.visible
                    text: "组合已有风格"
                }
                RowLayout {
                    visible: fieldVoice.visible && mixOptions.checked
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
                                ].concat(studio.styles.filter(s => s.id !== root.current.id))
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
        width: 390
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
        }
        ColumnLayout {
            AntField {
                id: sampleName
                objectName: "newStyleSampleName"
                visible: !learn.styleId
                Layout.fillWidth: true
                placeholderText: "风格名称（可留空，使用文件名）"
                Accessible.name: "新风格名称"
            }
            AntComboBox {
                id: learningModel
                visible: learn.needsCloud
                objectName: "referenceLearningModel"
                Layout.fillWidth: true
                model: learn.models
                textRole: "title"
                valueRole: "route"
                Accessible.name: "学习模型"
            }
            AntComboBox {
                id: learningConnection
                Layout.fillWidth: true
                visible: learn.needsCloud && learningModel.currentValue?.connectionId === "custom"
                model: learn.providers
                textRole: "name"
                valueRole: "id"
                Accessible.name: "学习模型连接"
            }
            AntField {
                id: learningModelId
                visible: learningConnection.visible
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: "云端模型 ID"
                Accessible.name: "学习模型 ID"
            }
            LabelText {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: learn.needsCloud ? "所选云端 AI 将分析样片画面、文案和节奏。可能发送抽帧、参考文稿及用于识别的音频片段。"
                                       : "仅学习音色时，在本机处理参考录音。"
                color: Theme.secondary
                font.pixelSize: 12
            }
            AntCheckBox {
                id: sceneStudy
                text: "画面、台词与剪辑动机"
                checked: true
            }
            AntCheckBox {
                id: writing
                text: "文案"
                checked: true
            }
            AntCheckBox {
                id: pace
                text: "节奏"
                checked: true
            }
            AntCheckBox {
                id: voice
                text: "配音"
                checked: true
            }
            AntCheckBox {
                id: captionLook
                text: "字幕样式"
                checked: true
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
        anchors.centerIn: Overlay.overlay
        width: 320
        modal: true
        title: root.section === "模型连接" ? "删除这个连接？" : root.section === "剪辑风格" ? "删除这个风格？" : "删除这条记忆？"
        standardButtons: Dialog.Yes | Dialog.No
        LabelText {
            text: (root.current.name || root.current.text || "").slice(0, 64)
        }
        onAccepted: root.section === "模型连接" ? studio.deleteConnection(root.current.id) : root.section === "剪辑风格" ? studio.deleteStyle(root.current.id) : studio.deleteMemory(root.current.id)
    }
}

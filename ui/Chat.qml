import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Panel {
    id: root
    required property var host
    readonly property alias resultAnchor: assistantIcon
    property bool projectChat: host.editing
    property var pausedJob: studio.jobs.find(j => j.status === "paused" && (projectChat ? j.projectId === studio.project.id : j.scope === "home")) || ({})
    property string scopeKey: studio.project.id || "home"
    property var expandedMessages: new Set()
    readonly property var liveMessages: studio.activeAssistantMessages || []
    property var liveMessageIds: []
    onLiveMessagesChanged: {
        const ids = liveMessages.map(message => message.id)
        if (ids.join(",") === liveMessageIds.join(","))
            return
        liveMessageIds = ids
        if (ids.length)
            Qt.callLater(conversation.positionViewAtEnd)
    }
    onScopeKeyChanged: Qt.callLater(function () {
        expandedMessages = new Set()
        if (draft)
            draft.text = studio.draft()
    })
    function setExpanded(id, expanded) {
        const next = new Set(expandedMessages)
        if (expanded)
            next.add(id)
        else
            next.delete(id)
        expandedMessages = next
    }
    function focusDraft() { draft.forceActiveFocus() }
    function sendDraft() {
        if (!draft.text.trim())
            return
        let t = draft.text
        draft.clear()
        studio.send(t)
    }
    function receive(drop) {
        if (drop.hasUrls)
            studio.attachUrls(drop.urls)
        else if (drop.source && drop.source.referenceKind === "project")
            studio.attachProject(drop.source.referenceId)
        else if (drop.source && drop.source.referenceKind === "folder")
            studio.attachFolder(drop.source.referenceId)
        else
            return
        drop.acceptProposedAction()
    }
    component MessageBubble: Column {
        id: row
        required property var message
        readonly property bool fromUser: message.role === "user"
        readonly property var execution: message.execution || ({})
        readonly property bool hasExecution: !fromUser && (execution.steps || []).length > 0
        readonly property bool expanded: root.expandedMessages.has(message.id)
        readonly property bool live: message.progress !== undefined
        readonly property string statusText: ({
            "queued": "等待中", "pending": "待处理", "steering": "正在引导",
            "received": "已接收", "running": "处理中", "error": "执行失败", "stopped": "已停止"
        })[message.status] || ""
        spacing: 4

        Rectangle {
            id: bubble
            objectName: "chatBubble-" + row.message.id
            anchors.left: row.fromUser ? undefined : parent.left
            anchors.right: row.fromUser ? parent.right : undefined
            width: Math.min(row.width * (row.fromUser ? .84 : .94),
                Math.max(row.hasExecution ? 248 : 56, measure.implicitWidth + 24))
            height: contents.implicitHeight + 18
            radius: 10
            color: row.fromUser ? Theme.selected : Theme.inset

            Text {
                id: measure
                visible: false
                text: body.text
                textFormat: Text.PlainText
                font: body.font
            }
            Column {
                id: contents
                x: 12
                y: 9
                width: parent.width - 24
                spacing: 6
                TextEdit {
                    id: body
                    width: parent.width
                    readOnly: true
                    selectByMouse: true
                    text: row.message.text || ""
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 13
                    color: Theme.text
                    textFormat: TextEdit.PlainText
                    TextActions { target: body; pointerArea: bubble; copyWhole: true }
                }
                AntProgressBar {
                    visible: row.live
                    width: parent.width
                    value: row.live ? row.message.progress : 0
                    implicitHeight: 4
                }
                ActionButton {
                    id: disclosure
                    objectName: "chatDetails-" + row.message.id
                    visible: row.hasExecution
                    width: Math.min(parent.width, implicitWidth)
                    implicitWidth: 108
                    implicitHeight: 26
                    plain: true
                    checkable: true
                    checked: row.expanded
                    text: "思路与操作"
                    Accessible.description: checked ? "已展开" : "已折叠"
                    onToggled: root.setExpanded(row.message.id, checked)
                    contentItem: Item {
                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            ThemedIcon {
                                anchors.verticalCenter: parent.verticalCenter
                                source: "icons/homeRight.svg"
                                width: 10
                                height: 10
                                rotation: disclosure.checked ? 90 : 0
                                Behavior on rotation {
                                    enabled: !Theme.reduceMotion
                                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                                }
                            }
                            LabelText { text: disclosure.text; color: Theme.secondary; font.pixelSize: 11 }
                        }
                    }
                }
                Loader {
                    width: parent.width
                    active: row.hasExecution && row.expanded
                    visible: active
                    sourceComponent: Column {
                        objectName: "chatExecution-" + row.message.id
                        spacing: 6
                        Rectangle { width: parent.width; height: 1; color: Theme.line }
                        LabelText {
                            width: parent.width
                            visible: !!text
                            text: row.execution.plan || ""
                            color: Theme.secondary
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                        }
                        Repeater {
                            model: row.execution.steps || []
                            RowLayout {
                                required property var modelData
                                width: parent.width
                                spacing: 8
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    LabelText {
                                        Layout.fillWidth: true
                                        text: modelData.label + (modelData.count > 1 ? " × " + modelData.count : "")
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 11
                                    }
                                    LabelText {
                                        Layout.fillWidth: true
                                        visible: !!modelData.detail
                                        text: modelData.detail || ""
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 11
                                        color: Theme.secondary
                                    }
                                }
                                LabelText {
                                    text: ({
                                        "pending": "待执行", "running": "进行中", "completed": "已处理",
                                        "failed": "未完成", "paused": "已暂停", "cancelled": "已停止",
                                        "queued": "等待中"
                                    })[modelData.status] || ""
                                    color: modelData.status === "failed" ? Theme.danger
                                        : modelData.status === "running" ? Theme.accent : Theme.secondary
                                    font.pixelSize: 10
                                }
                            }
                        }
                        LabelText {
                            visible: row.execution.omitted > 0
                            text: visible ? "另有 " + row.execution.omitted + " 项操作" : ""
                            color: Theme.muted
                            font.pixelSize: 10
                        }
                    }
                }
            }
        }
        Row {
            anchors.right: row.fromUser ? parent.right : undefined
            anchors.left: row.fromUser ? undefined : parent.left
            spacing: 5
            visible: row.statusText.length > 0
            LabelText { text: row.statusText; color: Theme.secondary; font.pixelSize: 11 }
            ActionButton {
                visible: row.message.status === "queued"
                text: "立即引导"
                onClicked: studio.steer(row.message.id)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            ThemedIcon {
                id: assistantIcon
                source: root.projectChat ? "icons/editAssist.svg" : "icons/home12.svg"
                sourceSize.width: 18
                sourceSize.height: 18
            }
            LabelText {
                text: root.projectChat ? "剪辑助手" : "项目助手"
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            ActionButton {
                hint: "用量统计"
                glyph: "home6"
                plain: true
                onClicked: root.host.showManager("用量统计")
            }
            ActionButton {
                visible: root.projectChat
                glyph: "editClock"
                plain: true
                hint: "编辑历史"
                onClicked: root.host.showManager("编辑历史")
            }
        }
        ListView {
            id: conversation
            objectName: "assistantConversation"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 16
            model: studio.messages
            onCountChanged: Qt.callLater(positionViewAtEnd)
            ScrollBar.vertical: ScrollBar {}
            delegate: MessageBubble {
                required property var modelData
                message: modelData
                width: ListView.view.width - 8
            }
            footer: Column {
                width: conversation.width - 8
                topPadding: runningRows.count > 0 && conversation.count > 0 ? conversation.spacing : 0
                spacing: conversation.spacing
                Repeater {
                    id: runningRows
                    model: root.liveMessageIds
                    delegate: MessageBubble {
                        required property string modelData
                        message: root.liveMessages.find(entry => entry.id === modelData) || ({})
                        width: conversation.width - 8
                    }
                }
            }
        }
        Flickable {
            visible: studio.attachments.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            contentWidth: chips.width
            clip: true
            Row {
                id: chips
                spacing: 4
                Repeater {
                    model: studio.attachments
                    ActionButton {
                        id: chip
                        required property var modelData
                        property var roles: [["auto", "自动识别"], ["source", "主素材"], ["reference", "参考"], ["music", "音乐"], ["subtitles", "字幕"], ["script", "文案"]]
                        text: (({
                                    "project": "项目",
                                    "folder": "文件夹",
                                    "video": "视频",
                                    "audio": "音频",
                                    "image": "图片",
                                    "directory": "文件夹",
                                    "subtitle": "字幕",
                                    "text": "文档"
                                })[modelData.kind] || "文件") + " · " + modelData.name + (modelData.role && modelData.role !== "auto" ? " · " + ((roles.find(r => r[0] === modelData.role) || [])[1] || modelData.role) : "")
                        hint: "选择附件用途或移除"
                        onClicked: roleMenu.popup()
                        AntMenu {
                            id: roleMenu
                            Repeater {
                                model: chip.roles
                                AntMenuItem {
                                    required property var modelData
                                    text: modelData[1]
                                    checkable: true
                                    checked: (chip.modelData.role || "auto") === modelData[0]
                                    onTriggered: studio.setAttachmentRole(chip.modelData.id, modelData[0])
                                }
                            }
                            MenuSeparator {}
                            AntMenuItem {
                                text: "移除附件"
                                onTriggered: studio.removeAttachment(chip.modelData.id)
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: root.width < 240 ? 148 : 130
            radius: 8
            color: Theme.control
            border.color: draft.activeFocus ? Theme.focus : Theme.strongLine
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 5
                spacing: 2
                AntTextArea {
                    id: draft
                    objectName: "assistantDraft"
                    Component.onCompleted: text = studio.draft()
                    onTextChanged: studio.setDraft(text)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignTop
                    color: Theme.text
                    placeholderTextColor: Theme.muted
                    placeholderText: root.projectChat ? "描述你的剪辑需求…" : "给项目助手发消息，或拖入项目、文件夹和文件…"
                    font.pixelSize: 12
                    background: null
                    selectByMouse: true
                    Keys.onReturnPressed: function (event) {
                        if (!(event.modifiers & Qt.ShiftModifier)) {
                            root.sendDraft()
                            event.accepted = true
                        } else
                            event.accepted = false
                    }
                }
                ChatModels { id: chatModels; Layout.fillWidth: true; host: root.host }
                LabelText {
                    visible: !!chatModels.selected.catalogError
                    text: "模型目录不可用，可填写模型 ID"
                    color: Theme.secondary
                    Layout.fillWidth: true
                    font.pixelSize: 11
                    ToolTip.visible: catalogHint.hovered
                    ToolTip.text: chatModels.selected.catalogError || ""
                    HoverHandler { id: catalogHint }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    ActionButton {
                        glyph: "editPlus1"
                        plain: true
                        implicitHeight: 24
                        hint: "添加附件"
                        onClicked: attachMenu.popup()
                        AntMenu {
                            id: attachMenu
                            AntMenuItem {
                                text: "添加本地文件"
                                onTriggered: root.host.pick(true)
                            }
                            AntMenuItem {
                                text: "添加源文件夹"
                                onTriggered: root.host.pickFolder()
                            }
                            AntMenuItem {
                                text: "已保存的素材目录"
                                onTriggered: root.host.showManager("素材目录")
                            }
                        }
                    }
                    ActionButton {
                        readonly property var activeStyle: studio.styles.find(s => s.id === studio.activeStyleId) || {}
                        text: (activeStyle.name || "风格").slice(0, 10)
                        plain: true
                        implicitHeight: 24
                        hint: "剪辑风格 · " + (activeStyle.name || "")
                        onClicked: styleMenu.popup()
                        AntMenu {
                            id: styleMenu
                            Instantiator {
                                model: studio.styles
                                onObjectAdded: (index, item) => styleMenu.insertItem(index, item)
                                onObjectRemoved: (index, item) => styleMenu.removeItem(item)
                                delegate: AntMenuItem {
                                    required property var modelData
                                    text: modelData.name
                                    checkable: true
                                    checked: modelData.id === studio.activeStyleId
                                    onTriggered: studio.activeStyleId = modelData.id
                                }
                            }
                            AntMenuItem {
                                text: "从视频学习风格…"
                                onTriggered: root.host.learnFromVideo()
                            }
                            AntMenuItem {
                                text: "管理风格…"
                                onTriggered: root.host.showManager("剪辑风格")
                            }
                        }
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        visible: studio.busy
                        text: "停止"
                        implicitHeight: 24
                        onClicked: studio.stopTask()
                    }
                    ActionButton {
                        visible: !studio.busy && !!root.pausedJob.id
                        text: "恢复任务"
                        implicitHeight: 24
                        onClicked: studio.retryJob(root.pausedJob.id)
                    }
                    ActionButton {
                        visible: !studio.busy && studio.messages.some(m => m.status === "queued" || m.status === "pending")
                        text: "继续队列"
                        implicitHeight: 24
                        onClicked: studio.resumeQueue()
                    }
                    ActionButton {
                        objectName: "assistantSend"
                        glyph: root.projectChat && !studio.busy ? "editSend" : ""
                        hint: "发送消息"
                        text: studio.busy ? "排队" : root.projectChat ? "" : "发送"
                        implicitHeight: 24
                        enabled: draft.text.trim().length > 0
                        onClicked: root.sendDraft()
                    }
                }
            }
        }
    }
    DropArea {
        anchors.fill: parent
        onDropped: drop => root.receive(drop)
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            radius: 8
            border.color: Theme.focus
            border.width: 2
            visible: parent.containsDrag
        }
    }
}

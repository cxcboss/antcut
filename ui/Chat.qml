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
    onScopeKeyChanged: Qt.callLater(function () {
        if (draft)
            draft.text = studio.draft()
    })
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
        ColumnLayout {
            visible: studio.busy
            Layout.fillWidth: true
            spacing: 3
            Repeater {
                model: studio.jobs.filter(j => j.status === "running" && (root.projectChat ? j.projectId === studio.project.id : j.scope === "home"))
                ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2
                    LabelText {
                        text: modelData.phase || "处理中"
                        Layout.fillWidth: true
                        color: Theme.secondary
                        font.pixelSize: 11
                    }
                    AntProgressBar {
                        Layout.fillWidth: true
                        value: modelData.progress || 0
                        implicitHeight: 5
                    }
                }
            }
        }
        ListView {
            id: conversation
            objectName: "assistantConversation"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 9
            model: studio.messages
            onCountChanged: Qt.callLater(positionViewAtEnd)
            ScrollBar.vertical: ScrollBar {}
            delegate: Column {
                required property var modelData
                width: ListView.view.width - 8
                spacing: 4
                LabelText {
                    text: modelData.role === "user" ? "你" : "剪辑助手"
                    color: Theme.secondary
                    font.pixelSize: 11
                }
                Rectangle {
                    width: parent.width
                    height: bubble.implicitHeight + 16
                    radius: 7
                    color: modelData.role === "user" ? Theme.inset : Theme.surface
                    TextEdit {
                        id: bubble
                        x: 8
                        y: 8
                        width: parent.width - 16
                        readOnly: true
                        selectByMouse: true
                        text: modelData.text || ""
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: 13
                        color: Theme.text
                        textFormat: TextEdit.PlainText
                    }
                }
                Row {
                    spacing: 5
                    LabelText {
                        text: ({
                                "queued": "等待中",
                                "pending": "待处理",
                                "steering": "正在引导",
                                "received": "已接收",
                                "running": "处理中",
                                "error": "执行失败",
                                "stopped": "已停止"
                            })[modelData.status] || ""
                        font.pixelSize: 11
                    }
                    ActionButton {
                        visible: modelData.status === "queued"
                        text: "立即引导"
                        onClicked: studio.steer(modelData.id)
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

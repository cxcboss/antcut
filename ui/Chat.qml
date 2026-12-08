import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Panel {
    id: root
    required property var host
    signal stopRequested()
    readonly property alias resultAnchor: assistantIcon
    property bool projectChat: host.editing
    readonly property bool activeScope: projectChat === host.editing
    property var pausedJob: studio.activeJobsView.find(j => j.status === "paused" && (projectChat ? j.projectId === studio.project.id : j.scope === "home")) || ({})
    property string scopeKey: studio.project.id || "home"
    property var expandedMessages: ({})
    property double currentClock: Date.now()
    property int historyCount: 0
    property bool hasEarlier: false
    property bool hasQueuedMessages: false
    property bool submitting: false
    readonly property int historyPageSize: 30
    property int historyLimit: historyPageSize
    property var liveMessages: []
    readonly property var activeStyle: studio.styles.find(style => style.id === studio.activeStyleId) || ({})
    readonly property string styleStarterPrompt: "按照选择的风格剪辑视频"
    readonly property bool showStyleStarter: projectChat && scopeKey !== "home" && historyCount === 0 && liveMessages.length === 0
    readonly property bool hasStarterVideo: showStyleStarter && ((studio.project.clips || []).some(clip =>
        clip.track === "video" && !clip.disabled && (clip.opacity ?? 1) > 0) || studio.hasVisualAsset || studio.attachments.some(attachment =>
        attachment.role !== "reference" && (attachment.kind === "video" || attachment.kind === "directory")))
    readonly property var plans: activeScope && !projectChat ? studio.homePlans : []
    readonly property var attachmentRoles: [["auto", "自动识别"], ["source", "主素材"], ["reference", "参考"],
        ["music", "音乐"], ["subtitles", "字幕"], ["script", "文案"]]
    property bool plansExpanded: true
    property bool mentionDismissed: false
    readonly property var mention: projectChat || mentionDismissed ? null :
        draft.text.slice(0, draft.cursorPosition).match(/@([^\s@，,。！？：:「」]{0,28})$/)
    readonly property var matchingStyles: mention ?
        studio.styles.filter(style => style.name.toLowerCase().includes(mention[1].toLowerCase())).slice(0, 6) : []
    property bool historyDirty: true
    property bool liveDirty: true
    property bool restoringDraft: false
    readonly property int columnWidth: Math.max(0, Math.min(width - 32, 660))
    readonly property bool compact: columnWidth < 260

    ListModel { id: messageRows }
    Connections {
        target: studio
        function onConversationChanged() {
            if (!root.activeScope) return
            root.historyDirty = true
            if (!refreshThread.running) refreshThread.start()
        }
        function onJobsChanged() {
            if (!root.activeScope || !root.projectChat) return
            root.liveDirty = true
            if (!refreshThread.running) refreshThread.start()
        }
    }
    Timer { id: refreshThread; interval: 50; onTriggered: root.refreshMessages() }
    function refreshMessages() {
        const readHistory = historyDirty
        const readLive = liveDirty
        historyDirty = false
        liveDirty = false
        let entries = []
        let firstRow = historyCount
        if (readHistory) {
            const page = activeScope ? studio.messagePage(historyLimit) : ({messages: []})
            entries = page.messages
            historyCount = entries.length
            hasEarlier = !!page.hasEarlier
            hasQueuedMessages = !!page.hasQueued
            firstRow = 0
        }
        if (readLive)
            liveMessages = activeScope && projectChat ? studio.activeAssistantMessages : []
        if (!readHistory && !readLive) return

        // Progress updates touch only the live rows after the saved conversation.
        entries = entries.concat(liveMessages)
        const desired = new Set(entries.map(entry => entry.id))
        for (let i = messageRows.count - 1; i >= firstRow; --i)
            if (!desired.has(messageRows.get(i).messageId)) messageRows.remove(i)
        for (let i = 0; i < entries.length; ++i) {
            const row = firstRow + i
            const entry = entries[i]
            const progress = entry.progress ?? -1
            const payload = JSON.stringify(entry, (key, value) => key === "progress" ? undefined : value)
            if (row >= messageRows.count || messageRows.get(row).messageId !== entry.id) {
                let existing = row + 1
                while (existing < messageRows.count && messageRows.get(existing).messageId !== entry.id) ++existing
                if (existing === messageRows.count || row >= messageRows.count) {
                    messageRows.insert(row, {messageId: entry.id, payload: payload, progressValue: progress})
                    continue
                }
                messageRows.move(existing, row, 1)
            }
            const saved = messageRows.get(row)
            if (saved.payload !== payload) messageRows.setProperty(row, "payload", payload)
            if (saved.progressValue !== progress) messageRows.setProperty(row, "progressValue", progress)
        }
    }
    onScopeKeyChanged: scopeReset.restart()
    Component.onCompleted: scopeReset.start()
    Timer {
        id: scopeReset
        interval: 0
        onTriggered: {
            refreshThread.stop()
            messageRows.clear()
            root.expandedMessages = ({})
            root.historyLimit = root.historyPageSize
            root.historyDirty = true
            root.liveDirty = true
            root.refreshMessages()
            conversation.showLatest()
            root.restoringDraft = true
            draft.text = root.activeScope ? studio.draft() : ""
            root.restoringDraft = false
        }
    }
    function setExpanded(id, expanded) {
        expandedMessages = Object.assign({}, expandedMessages, {[id]: expanded})
    }
    Timer {
        interval: 1000
        running: root.visible && root.liveMessages.some(message => message.planning)
        repeat: true
        triggeredOnStart: true
        onTriggered: root.currentClock = Date.now()
    }
    function focusDraft() { draft.forceActiveFocus() }
    function attachmentLabel(attachment) {
        const kind = ({
            "project": "项目", "folder": "文件夹", "video": "视频", "audio": "音频",
            "image": "图片", "directory": "文件夹", "subtitle": "字幕", "text": "文档"
        })[attachment.kind] || "文件"
        const role = attachment.role && attachment.role !== "auto"
            ? (attachmentRoles.find(entry => entry[0] === attachment.role)?.[1] || "") : ""
        return kind + (attachment.name ? " · " + attachment.name : "") + (role ? " · " + role : "")
    }
    function insertStyle(style) {
        if (!style || !mention) return
        const end = draft.cursorPosition
        const start = end - mention[0].length
        draft.remove(start, end)
        draft.insert(start, "@「" + style.name + "」 ")
        draft.forceActiveFocus()
    }
    function submitMessage(text, fromDraft) {
        if (submitting || !activeScope || !text.trim()) return
        submitting = true
        try {
            if (!studio.send(text)) return
            if (fromDraft) {
                restoringDraft = true
                draft.clear()
                restoringDraft = false
            } else if (draft.text.length) {
                studio.setDraft(draft.text)
            }
            refreshMessages()
            conversation.showLatest()
        } finally {
            submitting = false
        }
    }
    function sendDraft() { submitMessage(draft.text, true) }
    function receive(drop) {
        if (drop.hasUrls)
            studio.attachUrls(drop.urls)
        else if (!root.projectChat && drop.source?.referenceItems?.length)
            studio.attachLibraryItems(drop.source.referenceItems)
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
        required property real progressValue
        readonly property bool fromUser: message.role === "user"
        readonly property var attachments: message.attachments || []
        readonly property var execution: message.execution || ({})
        readonly property var titleSuggestion: message.titleSuggestion || ({})
        readonly property bool hasExecution: !fromUser && (execution.steps || []).length > 0
        readonly property bool live: progressValue >= 0
        readonly property bool expanded: root.expandedMessages[message.id] ?? row.live
        readonly property int elapsed: message.planning && message.createdAt ? Math.max(0,
            Math.floor((root.currentClock - Date.parse(message.createdAt)) / 1000)) : 0
        readonly property string styleName: root.projectChat && fromUser && message.text === root.styleStarterPrompt
            ? (studio.styles.find(style => style.id === message.styleId)?.name || "") : ""
        readonly property string statusText: ({
            "queued": "等待中", "pending": "待处理", "steering": "正在引导",
            "received": "已接收", "running": "处理中", "error": "执行失败", "stopped": "已停止"
        })[message.status] || ""
        spacing: 6

        Row {
            x: 2
            spacing: 7
            width: parent.width - 4
            Rectangle {
                width: 5
                height: 5
                radius: width / 2
                anchors.verticalCenter: parent.verticalCenter
                color: row.fromUser ? Theme.focus : Theme.secondary
            }
            LabelText {
                text: row.fromUser ? "你" : (root.projectChat ? "剪辑助手" : "项目助手")
                font.pixelSize: 11
                font.weight: Font.DemiBold
                color: Theme.secondary
            }
        }
        Rectangle {
            id: bubble
            objectName: "chatBubble-" + row.message.id
            width: row.width
            height: contents.implicitHeight + 22
            radius: 9
            color: row.fromUser ? Theme.selected : Theme.inset
            border.color: Theme.line

            Column {
                id: contents
                x: 12
                y: 11
                width: parent.width - 24
                spacing: 8
                TextEdit {
                    id: body
                    objectName: "chatMessageText"
                    width: parent.width
                    readOnly: true
                    selectByMouse: true
                    text: row.styleName ? row.message.text + "\n风格 · " + row.styleName : (row.message.text || "")
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 14
                    color: Theme.text
                    textFormat: TextEdit.PlainText
                    TextActions { target: body; pointerArea: bubble; copyWhole: true }
                }
                Flow {
                    id: attachmentChips
                    visible: row.attachments.length > 0
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: row.attachments
                        Rectangle {
                            required property var modelData
                            required property int index
                            objectName: "chatAttachment-" + index
                            width: Math.min(attachmentChips.width, chipLabel.implicitWidth + 14)
                            height: 22
                            radius: 5
                            color: Theme.control
                            border.color: Theme.line
                            LabelText {
                                id: chipLabel
                                objectName: "chatAttachmentLabel"
                                anchors.fill: parent
                                anchors.leftMargin: 7
                                anchors.rightMargin: 7
                                text: root.attachmentLabel(parent.modelData)
                                textFormat: Text.PlainText
                                font.pixelSize: 11
                                color: Theme.secondary
                            }
                            HoverHandler { id: chipHover }
                            ToolTip.visible: chipHover.hovered && chipLabel.truncated
                            ToolTip.text: chipLabel.text
                        }
                    }
                }
                RowLayout {
                    visible: row.titleSuggestion.state === "pending"
                    width: parent.width
                    ActionButton {
                        objectName: "adoptProjectTitle-" + row.message.id
                        text: "使用建议名称"
                        enabled: !studio.busy
                        onClicked: studio.resolveProjectTitle(row.message.id, true)
                    }
                    ActionButton {
                        text: "保留原名"
                        plain: true
                        onClicked: studio.resolveProjectTitle(row.message.id, false)
                    }
                }
                LabelText {
                    readonly property string result: ({
                        adopted: "已采用", kept: "已保留原名", expired: "项目已更新，建议已失效"
                    })[row.titleSuggestion.state] || ""
                    width: parent.width
                    visible: !!result
                    text: result
                    color: Theme.secondary
                    font.pixelSize: 11
                }
                AntProgressBar {
                    visible: row.live
                    width: parent.width
                    value: Math.max(0, row.progressValue)
                    indeterminate: !!row.message.planning
                    implicitHeight: 4
                }
                LabelText {
                    visible: !!row.message.planning && row.elapsed >= 5
                    width: parent.width
                    text: row.elapsed >= 60
                        ? "已用时 " + Math.floor(row.elapsed / 60) + " 分 " + row.elapsed % 60 + " 秒"
                        : "已用时 " + row.elapsed + " 秒"
                    color: Theme.secondary
                    font.pixelSize: 10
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
                            textFormat: Text.PlainText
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
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 11
                                    }
                                    LabelText {
                                        Layout.fillWidth: true
                                        visible: !!modelData.detail
                                        text: modelData.detail || ""
                                        textFormat: Text.PlainText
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
            x: 3
            spacing: 5
            visible: row.statusText.length > 0
            LabelText { text: row.statusText; color: Theme.secondary; font.pixelSize: 11 }
            ActionButton {
                visible: root.projectChat && row.message.status === "queued"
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
                objectName: root.projectChat ? "editorModelSettings" : "assistantModelSettings"
                text: root.compact ? "" : "模型设置"
                hint: "模型设置"
                glyph: "editTune"
                plain: true
                onClicked: root.host.showManager("模型连接")
            }
            ActionButton {
                visible: root.projectChat
                glyph: "home6"
                plain: true
                hint: "用量统计"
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
        Rectangle {
            objectName: "homeTaskPlan"
            visible: root.plans.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: planBox.implicitHeight + 12
            color: Theme.inset
            radius: 7
            border.color: Theme.line
            ColumnLayout {
                id: planBox
                anchors.fill: parent
                anchors.margins: 6
                spacing: 3
                ActionButton {
                    Layout.fillWidth: true
                    plain: true
                    glyph: "homeList"
                    text: "任务计划 · " + root.plans.length + " 组 " + (root.plansExpanded ? "⌃" : "⌄")
                    onClicked: root.plansExpanded = !root.plansExpanded
                }
                Flickable {
                    id: planScroll
                    visible: root.plansExpanded
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(138, planRows.implicitHeight)
                    contentWidth: width
                    contentHeight: planRows.implicitHeight
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    Column {
                        id: planRows
                        width: planScroll.width - 10
                        spacing: 8
                        Repeater {
                            model: root.plans
                            Column {
                                required property var modelData
                                width: planRows.width
                                spacing: 4
                                LabelText {
                                    width: parent.width
                                    font.weight: Font.DemiBold
                                    font.pixelSize: 11
                                    text: parent.modelData.title
                                }
                                LabelText {
                                    visible: text.length > 0
                                    width: parent.width
                                    text: parent.modelData.summary
                                    color: Theme.secondary
                                    font.pixelSize: 11
                                }
                                LabelText {
                                    visible: !parent.modelData.steps.length
                                    text: "等候安排"
                                    color: Theme.secondary
                                    font.pixelSize: 11
                                }
                                Repeater {
                                    model: parent.modelData.steps
                                    RowLayout {
                                        required property var modelData
                                        width: parent.width
                                        ThemedIcon {
                                            source: "icons/" + (parent.modelData.status === "completed" ? "editCheckCircle" : "homeClock") + ".svg"
                                            Layout.preferredWidth: 12
                                            Layout.preferredHeight: 12
                                        }
                                        LabelText {
                                            Layout.fillWidth: true
                                            text: parent.modelData.name
                                            font.pixelSize: 11
                                        }
                                        LabelText {
                                            Layout.maximumWidth: parent.width * .51
                                            text: (parent.modelData.phase || "等待安排") +
                                                (parent.modelData.status === "running" && parent.modelData.progress > 0
                                                ? " " + Math.round(100 * parent.modelData.progress) + "%" : "")
                                            color: parent.modelData.status === "failed" ? Theme.danger : Theme.secondary
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        ListView {
            id: conversation
            objectName: root.activeScope ? "assistantConversation" : ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            boundsBehavior: Flickable.DragAndOvershootBounds
            clip: true
            spacing: 17
            cacheBuffer: 220
            model: messageRows
            property bool followingLatest: true

            function positionAtLatest() {
                if (!followingLatest || dragging || flicking || chatScrollbar.pressed)
                    return
                forceLayout()
                positionViewAtEnd()
            }
            function showLatest() {
                followingLatest = true
                Qt.callLater(positionAtLatest)
            }
            function loadEarlier() {
                const previousCount = root.historyCount
                followingLatest = false
                root.historyLimit += root.historyPageSize
                root.historyDirty = true
                root.refreshMessages()
                forceLayout()
                positionViewAtIndex(root.historyCount - previousCount, ListView.Beginning)
            }
            onHeightChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onContentHeightChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onCountChanged: if (followingLatest) Qt.callLater(positionAtLatest)
            onMovementStarted: followingLatest = false
            onMovementEnded: if (atYEnd) followingLatest = true
            ScrollBar.vertical: ScrollBar {
                id: chatScrollbar
                onPressedChanged: conversation.followingLatest = !pressed && conversation.atYEnd
            }

            header: Column {
                width: conversation.width
                bottomPadding: root.showStyleStarter || earlier.visible ? 12 : 0
                Column {
                    visible: root.showStyleStarter
                    width: parent.width
                    spacing: 5
                    ActionButton {
                        id: styleStarter
                        objectName: root.projectChat ? "assistantStyleStarter" : ""
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(root.columnWidth, implicitWidth)
                        text: root.styleStarterPrompt
                        hint: root.activeStyle.name ? "剪辑风格 · " + root.activeStyle.name : "选择剪辑风格"
                        enabled: root.hasStarterVideo
                        onClicked: {
                            if (!root.activeStyle.id) {
                                styleMenu.popup()
                                return
                            }
                            if (root.showStyleStarter) root.submitMessage(root.styleStarterPrompt, false)
                        }
                    }
                    LabelText {
                        visible: !styleStarter.enabled
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "先导入视频或图片"
                        color: Theme.secondary
                        font.pixelSize: 11
                    }
                }
                ActionButton {
                    id: earlier
                    objectName: root.activeScope ? "loadEarlierChatMessages" : ""
                    visible: root.hasEarlier
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "查看更早消息"
                    plain: true
                    onClicked: conversation.loadEarlier()
                }
            }
            delegate: Item {
                id: messageItem
                required property string payload
                required property real progressValue
                width: ListView.view.width
                height: bubbleContent.implicitHeight + 8
                MessageBubble {
                    id: bubbleContent
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: root.columnWidth
                    message: JSON.parse(messageItem.payload)
                    progressValue: messageItem.progressValue
                }
            }
            footer: Item { width: conversation.width; height: messageRows.count ? 46 : 0 }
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
                        text: root.attachmentLabel(modelData)
                        hint: "选择附件用途或移除"
                        onClicked: roleMenu.popup()
                        AntMenu {
                            id: roleMenu
                            Repeater {
                                model: root.attachmentRoles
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
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.columnWidth
            Layout.preferredHeight: composer.implicitHeight + 14
            radius: 10
            color: Theme.control
            border.color: draft.activeFocus ? Theme.focus : Theme.strongLine
            ColumnLayout {
                id: composer
                anchors.fill: parent
                anchors.margins: 7
                spacing: 4
                ScrollView {
                    id: draftScroll
                    objectName: root.activeScope ? "assistantDraftScroll" : ""
                    readonly property real contentY: contentItem.contentY
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(Math.max(38, draft.contentHeight + draft.topPadding + draft.bottomPadding),
                        Math.max(64, Math.min(220, root.height * .32)))
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical.policy: ScrollBar.AsNeeded
                    function revealCaret() {
                        if (!draft.activeFocus || !contentItem) return
                        const caret = draft.cursorRectangle
                        const minY = Math.max(0, caret.y + caret.height + draft.bottomPadding - availableHeight)
                        const maxY = Math.max(0, caret.y - draft.topPadding)
                        const endY = Math.max(0, contentHeight - availableHeight)
                        contentItem.contentY = Math.min(endY, Math.max(minY, Math.min(maxY, contentItem.contentY)))
                    }
                    onHeightChanged: Qt.callLater(revealCaret)
                    AntTextArea {
                        id: draft
                        objectName: root.activeScope ? "assistantDraft" : ""
                        onTextChanged: {
                            root.mentionDismissed = false
                            styleSuggestions.choice = 0
                            if (root.activeScope && !root.restoringDraft) studio.setDraft(text)
                        }
                        onCursorRectangleChanged: Qt.callLater(draftScroll.revealCaret)
                        onActiveFocusChanged: if (activeFocus) Qt.callLater(draftScroll.revealCaret)
                        rightPadding: 15
                        wrapMode: TextEdit.Wrap
                        verticalAlignment: TextEdit.AlignTop
                        color: Theme.text
                        placeholderTextColor: Theme.muted
                        placeholderText: root.projectChat ? "描述你的剪辑需求…" : "拖入素材或项目，输入要求。用 @ 提及风格。"
                        font.pixelSize: 14
                        background: null
                        selectByMouse: true
                        function submit(event) {
                            if (inputMethodComposing) {
                                event.accepted = false
                                return
                            }
                            if (!(event.modifiers & Qt.ShiftModifier)) {
                                if (styleSuggestions.visible)
                                    root.insertStyle(root.matchingStyles[styleSuggestions.choice])
                                else root.sendDraft()
                                event.accepted = true
                            } else
                                event.accepted = false
                        }
                        Keys.onReturnPressed: event => submit(event)
                        Keys.onEnterPressed: event => submit(event)
                        Keys.onPressed: event => {
                            if (!styleSuggestions.visible) return
                            if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                                const count = root.matchingStyles.length
                                styleSuggestions.choice = (styleSuggestions.choice + count +
                                    (event.key === Qt.Key_Down ? 1 : -1)) % count
                            } else if (event.key === Qt.Key_Tab) {
                                root.insertStyle(root.matchingStyles[styleSuggestions.choice])
                            } else if (event.key === Qt.Key_Escape) {
                                root.mentionDismissed = true
                            } else return
                            event.accepted = true
                        }
                        Popup {
                            id: styleSuggestions
                            objectName: root.activeScope ? "assistantStyleMentions" : ""
                            parent: draftScroll
                            y: -height - 4
                            width: Math.min(240, draft.width)
                            padding: 4
                            property int choice: 0
                            visible: draft.activeFocus && root.matchingStyles.length > 0
                            closePolicy: Popup.NoAutoClose
                            background: Rectangle { color: Theme.raised; border.color: Theme.strongLine; radius: 7 }
                            contentItem: Column {
                                Repeater {
                                    model: root.matchingStyles
                                    ActionButton {
                                        required property var modelData
                                        required property int index
                                        width: parent.width
                                        active: styleSuggestions.choice === index
                                        plain: true
                                        text: modelData.name
                                        onClicked: root.insertStyle(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
                ChatModels { id: chatModels; Layout.fillWidth: true; host: root.host; management: !root.projectChat }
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
                    visible: studio.busy || !!root.pausedJob.id || root.hasQueuedMessages
                    Layout.fillWidth: true
                    spacing: 4
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: root.activeScope ? "chatInterrupt" : ""
                        visible: studio.busy
                        text: root.projectChat ? "中断" : "停止"
                        implicitHeight: 24
                        onClicked: {
                            const editing = root.projectChat && studio.activeJobsView.some(job =>
                                job.projectId === root.scopeKey && job.status === "running")
                            if (editing) root.stopRequested()
                            else studio.stopTask()
                        }
                    }
                    ActionButton {
                        visible: !studio.busy && !!root.pausedJob.id
                        text: "恢复任务"
                        implicitHeight: 24
                        onClicked: studio.retryJob(root.pausedJob.id)
                    }
                    ActionButton {
                        visible: !studio.busy && root.hasQueuedMessages
                        text: "继续队列"
                        implicitHeight: 24
                        onClicked: studio.resumeQueue()
                    }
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
                        visible: root.projectChat
                        objectName: "editorStylePicker"
                        text: root.compact ? "风格"
                            : studio.activeStyleId === "none" ? "不选择风格" : (root.activeStyle.name || "风格").slice(0, 10)
                        plain: true
                        implicitHeight: 24
                        hint: studio.activeStyleId === "none" ? "不选择风格" : "剪辑风格 · " + (root.activeStyle.name || "")
                        onClicked: styleMenu.popup()
                        AntMenu {
                            id: styleMenu
                            AntMenuItem {
                                objectName: "editorStyleNone"
                                text: "不选择风格"
                                checkable: true
                                checked: studio.activeStyleId === "none"
                                onTriggered: studio.activeStyleId = "none"
                            }
                            Instantiator {
                                model: studio.styles
                                onObjectAdded: (index, item) => styleMenu.insertItem(index + 1, item)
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
                    ActionButton {
                        objectName: "editorSkillPicker"
                        visible: root.projectChat
                        text: "技能"
                        plain: true
                        implicitHeight: 24
                        hint: "剪辑技能 · " + (studio.editorSkills.find(s => s.id === studio.activeSkillId)?.name || "自动匹配")
                        onClicked: skillMenu.popup()
                        AntMenu {
                            id: skillMenu
                            AntMenuItem {
                                text: "自动匹配技能"
                                checkable: true
                                checked: studio.activeSkillId === "auto"
                                onTriggered: studio.activeSkillId = "auto"
                            }
                            Instantiator {
                                model: studio.editorSkills
                                onObjectAdded: (index, menuItem) => skillMenu.insertItem(index + 1, menuItem)
                                onObjectRemoved: (index, menuItem) => skillMenu.removeItem(menuItem)
                                delegate: AntMenuItem {
                                    required property var modelData
                                    text: modelData.name
                                    checkable: true
                                    checked: studio.activeSkillId === modelData.id
                                    onTriggered: studio.activeSkillId = modelData.id
                                }
                            }
                        }
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        objectName: root.activeScope ? "assistantSend" : ""
                        glyph: root.projectChat && !studio.busy ? "editSend" : ""
                        hint: studio.busy ? "发送并排入队列" : "发送消息"
                        text: root.projectChat ? (studio.busy ? "排队" : "") : "发送"
                        primary: true
                        implicitHeight: 24
                        enabled: !root.submitting && draft.text.trim().length > 0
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

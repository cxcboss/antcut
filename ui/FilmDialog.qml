import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

AntDialog {
    id: popup
    required property var host
    required property var owner
    property string mode: "auto"
    property string origin: ""
    property bool advanced: false
    readonly property bool styled: mode === "style"
    readonly property bool skillMode: mode === "skill"
    readonly property var choices: styled ? host.styleSnapshot.filter(s => s.id !== "none" && s.id !== "auto"
        && studio.referenceTasks[s.id]?.status !== "running") : skillMode ? studio.editorSkills : []
    readonly property bool valid: origin === owner.scopeKey && owner.scopeReady && !studio.busy &&
        (!(styled || skillMode) || !!choices[picker.currentIndex]) && !message.inputMethodComposing
    objectName: owner.projectChat ? "filmDialog" : ""
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(448, parent ? parent.width - 32 : 448)
    height: Math.min(implicitHeight, parent ? parent.height - 32 : 520)
    modal: true
    title: styled ? "使用别人的风格剪辑" : skillMode ? "内置技能" : "AI 智能剪辑"
    function choose(kind) {
        origin = owner.scopeKey
        mode = kind
        advanced = false
        const preferred = styled ? studio.activeStyleId : studio.activeSkillId
        picker.currentIndex = Math.max(0, choices.findIndex(s => s.id === preferred))
        durationChoice.currentIndex = 0
        speech.checked = true
        captions.checked = true
        keep.checked = (studio.project.clips || []).length > 0 && !(kind === "auto" && studio.freshFilmSource())
        output.checked = false
        message.text = ""
        open()
    }
    function submit() {
        if (!valid) return
        const choice = choices[picker.currentIndex] || ({})
        const options = { seconds: [0,15,30,60,90,180][durationChoice.currentIndex],
            voice: speech.checked, captions: captions.checked, export: output.checked, preserve: keep.checked,
            skill: skillMode ? choice.id : "auto" }
        const text = (skillMode ? choice.name + " · " : "") + title + (message.text.trim() ? "\n" + message.text.trim() : "")
        if (studio.startFilm(styled ? choice.id : "none", text, options)) {
            close()
            owner.refreshMessages()
        }
    }
    contentItem: ScrollView {
        contentWidth: availableWidth
        implicitHeight: fields.implicitHeight
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: fields
            width: parent.width
            spacing: 12
            AntComboBox {
                id: picker
                objectName: "filmStyleChoice"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: popup.styled || popup.skillMode
                model: popup.choices
                textRole: "name"
                Accessible.name: popup.styled ? "剪辑风格" : "内置技能"
            }
            ActionButton {
                visible: popup.styled
                plain: true
                text: "从视频学习风格…"
                onClicked: { popup.close(); popup.host.learnFromVideo() }
            }
            RowLayout {
                Layout.fillWidth: true
                LabelText { text: "成片时长"; Layout.fillWidth: true }
                AntComboBox {
                    id: durationChoice
                    Accessible.name: "成片时长"
                    model: ["自动判断", "15 秒", "30 秒", "1 分钟", "90 秒", "3 分钟"]
                    Layout.preferredWidth: 144
                }
            }
            AntTextScroll {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                editor: message
                maximumEditorHeight: 120
                AntTextArea {
                    id: message
                    objectName: "filmBrief"
                    Accessible.name: "补充要求"
                    placeholderText: "补充要求（可选）"
                }
            }
            ActionButton {
                text: popup.advanced ? "收起选项" : "更多选项"
                plain: true
                onClicked: popup.advanced = !popup.advanced
            }
            RowLayout {
                visible: popup.advanced
                AntCheckBox { id: speech; text: "允许旁白" }
                AntCheckBox { id: captions; text: "允许字幕" }
            }
            AntCheckBox {
                id: keep
                objectName: "filmPreserve"
                visible: (studio.project.clips || []).length > 0
                text: "保留已有镜头顺序和时长"
            }
            AntCheckBox { id: output; text: "剪完导出视频" }
            LabelText {
                objectName: "filmVideoNotice"
                readonly property var connection: studio.connections.find(c => c.id === studio.activeConnectionId) || ({})
                readonly property string route: studio.videoRoute(connection.kind || "", connection.endpoint || "",
                    studio.editorModelChoices[studio.activeConnectionId] ?? connection.model ?? "")
                visible: !!route
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondary
                font.pixelSize: 12
                text: route === "openai_video" ? "将本次剪辑片段及启用的原声上传至 OpenAI，分析后请求删除。"
                    : (route === "codex_default" ? "若默认模型为 GPT-6.3 Astra，" : "")
                    + "将通过 Codex 视频工具上传剪辑片段及启用的原声。工具不可用时改用抽帧。"
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                ActionButton { text: "取消"; onClicked: popup.close() }
                ActionButton {
                    text: "开始剪辑"
                    objectName: "filmSubmit"
                    enabled: popup.valid
                    primary: true
                    onClicked: popup.submit()
                }
            }
        }
    }
}

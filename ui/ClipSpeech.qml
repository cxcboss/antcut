import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var clip
    signal readingRequested(string clipId, var source)
    property string pendingChoice: ""
    property string choiceClip: ""
    property string shownClip: ""
    readonly property var sibling: clip.pairId ? (studio.project.clips || []).find(c =>
        c.pairId === clip.pairId && c.id !== clip.id && c.track === (clip.track === "voice" ? "subtitle" : "voice")) || ({}) : ({})
    readonly property var voice: clip.track === "voice" ? clip : sibling
    readonly property var caption: clip.track === "subtitle" ? clip : sibling
    readonly property string line: caption.text || voice.text || ""
    readonly property string defaultStyle: studio.project.voiceStyleId || studio.activeStyleId || "plain"
    readonly property var options: {
        const styles = root.Window.window?.styleSnapshot || []
        const items = studio.voiceOptions.filter(v => v.id !== "reference" || root.savedChoice === "reference").map(v => ({
            id: v.id, name: v.name, detail: v.detail || "", cloud: v.backend === "edge" || v.backend === "azure"
        }))
        for (const s of styles) {
            const source = styles.find(other => other.id === s.voiceStyleId) || s
            items.push({id:"style:" + s.id, name:"风格 · " + s.name,
                        detail:source.voice || "", cloud:!!source.ttsConnectionId || (source.voicePreset || "").startsWith("azure:")})
        }
        return items
    }
    readonly property string savedChoice: voice.speechChoice || "style:" + defaultStyle
    readonly property string selected: (choiceClip === (clip.id || "") && pendingChoice) || savedChoice
    readonly property var option: options.find(o => o.id === selected)
    readonly property bool working: studio.speakingClipIds.includes(clip.id)
    readonly property bool previewing: !!clip.id && studio.previewVoiceId === clip.id + "/" + selected
    spacing: 7

    onClipChanged: {
        const next = clip?.id || ""
        if (shownClip && shownClip !== next && studio.previewVoiceId.startsWith(shownClip + "/"))
            studio.stopVoicePreview()
        shownClip = next
    }
    onSavedChoiceChanged: pendingChoice = ""
    onVisibleChanged: if (!visible && previewing) studio.stopVoicePreview()

    LabelText {
        text: "朗读音色"
        font.weight: Font.DemiBold
    }
    LabelText {
        visible: root.clip.track === "voice"
        Layout.fillWidth: true
        text: root.line
        color: Theme.secondary
        maximumLineCount: 3
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
    VoicePicker {
        objectName: root.objectName + "Picker"
        Layout.fillWidth: true
        options: root.options
        presetId: root.selected
        alternateName: root.voice.speechSource || "选择音色"
        cloudPreview: !!root.option?.cloud
        canPreview: !!root.line && !!root.option && !root.working && !studio.busy
        previewing: root.previewing
        onChosen: id => {
            if (root.previewing) studio.stopVoicePreview()
            root.choiceClip = root.clip.id
            root.pendingChoice = id
        }
        onPreviewRequested: {
            if (root.previewing) studio.stopVoicePreview()
            else studio.readClip(root.clip.id, root.selected, true)
        }
    }
    LabelText {
        visible: !!root.voice.id && !!root.caption.id && root.caption.text !== root.voice.text && !root.working
        Layout.fillWidth: true
        text: "字幕已改动，重新生成后会更新这段配音。"
        color: Theme.secondary
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }
    ActionButton {
        id: generate
        objectName: root.objectName + "Generate"
        Layout.fillWidth: true
        text: root.working ? "正在生成配音…" : root.voice.id ? "重新生成配音" : "生成配音"
        primary: true
        enabled: !!root.clip.id && !!root.option && !!root.line && !root.working && !studio.busy
        onClicked: {
            root.readingRequested(root.clip.id, generate)
            studio.readClip(root.clip.id, root.selected, false)
        }
    }
    LabelText {
        visible: root.previewing
        text: studio.previewVoiceStatus
        color: Theme.secondary
        font.pixelSize: 11
    }
}
